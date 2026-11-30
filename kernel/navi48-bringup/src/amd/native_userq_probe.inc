// native_userq_probe.inc - roadmap-4k160 0.0.819 (C5 / K1): the MES user-queue proof experiment (see n48_userq_pure.h).
// Included by native_s1c.cpp (inside namespace amdgpu), right before n1c_g2_stat. Root only (accel 103 page n48userq::kStatProbe),
// behind the boot-arg navi48-userq=1. Touches no session, no WindowServer path and no display register:
//   - memory of its own: one GART-bound kernel block (kept for the boot, never handed to anything else) and one 16 KiB block of
//     page-table pages from the visible pool;
//   - the MES API ring (ADD_QUEUE, REMOVE_QUEUE) under gRingLock, the lock the automatic recovery holds for its own MES call;
//   - one 64-bit doorbell in the GFX user-queue range.
namespace {
struct UqState {
    SysMem mem;            // n48userq::kBlockPages pages, physically contiguous, GART bound (under gCliLock, once per boot)
    uint64_t mc;           // its MC address
    VRAMAllocation pt;     // 16 KiB of the visible pool: the probe's page-table pages
    bool ptOk;
    uint32_t done;         // probes that reached ADD_QUEUE this boot
    bool stuck;            // a queue may still live in the MES (removal not acknowledged, or ADD_QUEUE timed out): no further probe
};
UqState gUq;
volatile UInt32 gUqRunning;
volatile uint32_t gUqDoorbell;     // the probe's doorbell (dword index) while its queue may raise end-of-pipe; 0 otherwise
uint64_t gUqEops, gUqEopLast, gUqEopOther;
// The page tables over BAR0, as PtMem, with pages from the probe's own block (4 at most: root, PDB1, PDB0, PTB).
struct UqPtMem {
    uint32_t used;
    uint64_t rd(uint64_t pa, uint32_t idx) { return RBAR0_64(*gCtx->dev, pa - gCtx->gmc.vram_base_offset + (uint64_t)idx * 8u); }
    void wr(uint64_t pa, uint32_t idx, uint64_t v) { WBAR0_64(*gCtx->dev, pa - gCtx->gmc.vram_base_offset + (uint64_t)idx * 8u, v); }
    uint64_t alloc_page() {
        if (used >= n48userq::kTablePages) return 0ull;
        return pa_of_mc(gUq.pt.gpu_va) + (uint64_t)(used++) * kPage;
    }
};
}  // namespace

// An end-of-pipe entry of the interrupt ring (Navi48Bringup::handleInterrupt, its work loop): counted for the probe when it carries the
// probe's doorbell in src_data[0] (gfx_v12_0_eop_irq: that is how Linux recognises a user queue's interrupt), or comes from a GFX queue
// other than 0 while a probe runs. Atomics only.
void n1c_userq_eop(uint8_t ringId, uint32_t d0) {
    const uint32_t db = __atomic_load_n(&gUqDoorbell, __ATOMIC_ACQUIRE);
    if (db == 0u) return;
    if (d0 == db) { __atomic_add_fetch(&gUqEops, 1ull, __ATOMIC_RELAXED); __atomic_store_n(&gUqEopLast, (uint64_t)ringId | ((uint64_t)d0 << 32), __ATOMIC_RELAXED); }
    else if (((ringId & 0x70u) >> 4) != 0u) { __atomic_add_fetch(&gUqEopOther, 1ull, __ATOMIC_RELAXED); __atomic_store_n(&gUqEopLast, (uint64_t)ringId | ((uint64_t)d0 << 32), __ATOMIC_RELAXED); }
}

// o[2] result (n48userq::Result)   o[3] ADD rc | REMOVE rc << 32   o[4] fence value   o[5] wait us | EOPs with our doorbell << 32
// o[6] MQD after: vmid | active << 8 | hqd_rptr << 32   o[7] read-pointer page (64-bit)   o[8] doorbell | PASID << 32
// o[9] VM faults during the probe | probes so far << 32   o[10] MC address of the block   o[11] root table pa   o[12] last EOP ring_id | src_data0 << 32
static IOReturn n1c_userq_probe(uint64_t *o) {
    namespace uq = n48userq;
    o[2] = uq::kNotRun;
    if (!mes_userq_latched_on()) { o[2] = uq::kOffLatch; return kIOReturnSuccess; }
    if (gCtx == nullptr || gCtx->dev == nullptr || !gCtx->cp.inited || hung_now() || mes_timeout_seen() ||
        lazy_lock(&gCliLock) == nullptr || lazy_lock(&gRingLock) == nullptr) { o[2] = uq::kNotReady; return kIOReturnSuccess; }
    if (!OSCompareAndSwap(0, 1, &gUqRunning)) { o[2] = uq::kBusy; return kIOReturnSuccess; }
    DeviceContext &dev = *gCtx->dev;
    uint32_t result = uq::kNotRun;
    do {
        if (!uq::may_run(true, false, gUq.done, gUq.stuck)) { result = uq::kBusy; break; }
        const uint32_t db = uq::doorbell_dw(dev.doorbell.index.gfx_ring0, dev.doorbell.index.gfx_userqueue_end);
        const uint32_t cntl = RREG32(dev, ctx_regs(kNativeVmid).cntl);   // the hub's context control as the sessions' VMIDs carry it (read only)
        if (db == 0u || (uint64_t)db * 4u + 8u > dev.bar2Size || !ctx_geometry_ok(cntl)) {
            N1C_LOG("userq probe: not ready: doorbell %#x, VM context control %#x (need the native geometry)", db, cntl);
            result = uq::kNotReady; break;
        }
        // ---- memory (once per boot; kept) ----
        bool memOk = true;
        IOLockLock(gCliLock);
        if (!gUq.mem.valid()) {
            uint64_t mc = 0;
            if (sysmem_alloc(gUq.mem, (uint64_t)uq::kBlockPages * kPage, kPage) != kIOReturnSuccess || !gUq.mem.valid()) { sysmem_free(gUq.mem); memOk = false; }
            else if (gmc_bind_existing(dev, gCtx->gmc, gUq.mem.bus, (uint64_t)uq::kBlockPages * kPage, &mc) != kIOReturnSuccess || mc == 0ull) { sysmem_free(gUq.mem); memOk = false; }
            else gUq.mc = mc;
        }
        if (memOk && !gUq.ptOk) {
            VRAMAllocation a {};
            if (gCtx->gmc.vram_alloc.alloc(16384ull, 16384ull, &a)) {
                const uint64_t off = a.gpu_va - gCtx->gmc.vram_start;
                if (a.size >= 16384ull && off + a.size <= dev.bar0Size) { gUq.pt = a; gUq.ptOk = true; }
                else gCtx->gmc.vram_alloc.free(a);
            }
            memOk = gUq.ptOk;
        }
        IOLockUnlock(gCliLock);
        if (!memOk) { result = uq::kNoMemory; break; }
        uint8_t *const cpu = static_cast<uint8_t *>(gUq.mem.cpu);
        const uint64_t bus = gUq.mem.bus, mc = gUq.mc;
        memset(cpu, 0, (size_t)uq::kBlockPages * kPage);
        bar0_memset_vram(dev, gUq.pt.gpu_va - gCtx->gmc.vram_start, 0, 16384ull);
        // ---- the address space ----
        UqPtMem pm { 0u };
        const uint64_t root = pm.alloc_page();
        const uint64_t lf = leaf_flags(N48N_VM_PAGE_READABLE | N48N_VM_PAGE_WRITEABLE | N48N_VM_PAGE_EXECUTABLE, false, true);   // system pages, as a GTT BO
        uint32_t mr = pt_map(root, uq::kVaRing, uq::kRingPages, bus + (uint64_t)uq::kPgRing * kPage, lf, pm);
        if (mr == kOk) mr = pt_map(root, uq::kVaRptr, 1ull, bus + (uint64_t)uq::kPgRptr * kPage, lf, pm);
        if (mr == kOk) mr = pt_map(root, uq::kVaWptr, 1ull, bus + (uint64_t)uq::kPgWptr * kPage, lf, pm);
        if (mr == kOk) mr = pt_map(root, uq::kVaShadow, uq::kShadowPages, bus + (uint64_t)uq::kPgShadow * kPage, lf, pm);
        if (mr == kOk) mr = pt_map(root, uq::kVaCsa, 1ull, bus + (uint64_t)uq::kPgCsa * kPage, lf, pm);
        if (mr != kOk) { N1C_LOG("userq probe: mapping failed (%#x, %u table pages used)", mr, pm.used); result = uq::kMapFailed; break; }
        // ---- the MQD ----
        GfxUserqMqdIn mq {};
        mq.mqd_mc = mc + (uint64_t)uq::kPgMqd * kPage; mq.ring_va = uq::kVaRing; mq.rptr_va = uq::kVaRptr; mq.wptr_va = uq::kVaWptr;
        mq.shadow_va = uq::kVaShadow; mq.csa_va = uq::kVaCsa; mq.fence_mc = mc + (uint64_t)uq::kPgFence * kPage;
        mq.ring_dwords = uq::kRingDwords; mq.doorbell_dw = db;
        uint32_t *const mqd = reinterpret_cast<uint32_t *>(cpu + (size_t)uq::kPgMqd * kPage);
        if (cp_gfx_userq_mqd_fill(mqd, mq) != kIOReturnSuccess) { result = uq::kMapFailed; break; }
        sysmem_wmb();
        amdgpu_hdp_flush(dev);
        // ---- ADD_QUEUE ----
        MESUserQueueInput in {};
        in.process_id = uq::kPasid; in.page_table_base_addr = root | kPteValid; in.process_va_end = kMaxPfn - 1ull;
        in.process_context_addr = mc + (uint64_t)uq::kPgProcCtx * kPage; in.gang_context_addr = mc + (uint64_t)uq::kPgGangCtx * kPage;
        in.mqd_addr = mq.mqd_mc; in.wptr_mc_addr = mc + (uint64_t)uq::kPgWptr * kPage; in.doorbell_offset = db;
        in.vm_context_cntl = cntl; in.queue_size_dw = uq::kRingDwords; in.priority = uq::kPriorityNormal;
        const uint64_t faults0 = __atomic_load_n(&gVmFaultsAll, __ATOMIC_RELAXED), eops0 = __atomic_load_n(&gUqEops, __ATOMIC_RELAXED);
        gUq.done++;
        N1C_LOG("userq probe %u: block mc %#llx (bus %#llx), root pa %#llx (%u table pages), doorbell %#x, PASID %#x, VM context control %#x",
                gUq.done, (unsigned long long)mc, (unsigned long long)bus, (unsigned long long)root, pm.used, db, uq::kPasid, cntl);
        __atomic_store_n(&gUqDoorbell, db, __ATOMIC_RELEASE);
        IOLockLock(gRingLock);
        const kern_return_t add = mes_add_user_gfx_queue(dev, gCtx->mes, in);
        IOLockUnlock(gRingLock);
        const bool added = add == kIOReturnSuccess;
        bool fence = false, removed = false;
        kern_return_t rem = kIOReturnNotReady;
        uint64_t fv = 0, waitNs = 0;
        if (added) {
            // ---- the job: two NOPs + PROTECTED_FENCE_SIGNAL, the write pointer, the doorbell ----
            uint32_t *const ring = reinterpret_cast<uint32_t *>(cpu + (size_t)uq::kPgRing * kPage);
            const uint64_t wptr = uq::job_build(ring);
            *reinterpret_cast<volatile uint64_t *>(cpu + (size_t)uq::kPgWptr * kPage) = wptr;
            sysmem_wmb();
            WDOORBELL64(dev, (uint64_t)db * 4u, wptr);
            volatile uint64_t *const fp = reinterpret_cast<volatile uint64_t *>(cpu + (size_t)uq::kPgFence * kPage);
            const uint64_t t0 = now_ns();
            for (;;) {
                sysmem_rmb();
                fv = *fp; waitNs = now_ns() - t0;
                if (uq::fence_done(fv, wptr)) { fence = true; break; }
                if (waitNs >= uq::kFenceWaitNs) break;
                if (waitNs < 2000000ull) IODelay(50); else IOSleep(1);
            }
            IOLockLock(gRingLock);
            rem = mes_remove_user_queue(dev, gCtx->mes, kMESQueueType_GFX, db, in.gang_context_addr);
            IOLockUnlock(gRingLock);
            removed = rem == kIOReturnSuccess;
        }
        IOSleep(2);   // a late end-of-pipe entry still finds the doorbell
        __atomic_store_n(&gUqDoorbell, 0u, __ATOMIC_RELEASE);
        if (uq::leaves_queue(added, removed) || add == kIOReturnTimeout) gUq.stuck = true;
        result = uq::verdict(added, fence, removed);
        const uint64_t eops = __atomic_load_n(&gUqEops, __ATOMIC_RELAXED) - eops0, faults = __atomic_load_n(&gVmFaultsAll, __ATOMIC_RELAXED) - faults0;
        const uint64_t rp = *reinterpret_cast<volatile uint64_t *>(cpu + (size_t)uq::kPgRptr * kPage);
        o[3] = (uint64_t)(uint32_t)add | ((uint64_t)(uint32_t)rem << 32);
        o[4] = fv;
        o[5] = ((waitNs / 1000ull) & 0xFFFFFFFFull) | (eops << 32);
        o[6] = (uint64_t)(mqd[uq::mqd::cp_gfx_hqd_vmid] & 0xFFu) | ((uint64_t)(mqd[uq::mqd::cp_gfx_hqd_active] & 0xFFu) << 8) | ((uint64_t)mqd[uq::mqd::cp_gfx_hqd_rptr] << 32);
        o[7] = rp;
        o[8] = (uint64_t)db | ((uint64_t)uq::kPasid << 32);
        o[9] = (faults & 0xFFFFFFFFull) | ((uint64_t)gUq.done << 32);
        o[10] = mc; o[11] = root;
        o[12] = __atomic_load_n(&gUqEopLast, __ATOMIC_RELAXED);
        N1C_LOG("userq probe %u: %s: ADD_QUEUE %#x, fence %llu (%s after %llu us), REMOVE_QUEUE %#x; end-of-pipe entries with our doorbell %llu "
                "(other-queue %llu, last ring_id %#llx data %#llx); MQD after: vmid %u active %u hqd_rptr %#x hqd_wptr %#x; read-pointer page %#llx; VM faults %llu%s",
                gUq.done, result == uq::kPass ? "PASS" : "FAIL", add, (unsigned long long)fv, fence ? "arrived" : "NOT seen", (unsigned long long)(waitNs / 1000ull), rem,
                (unsigned long long)eops, (unsigned long long)__atomic_load_n(&gUqEopOther, __ATOMIC_RELAXED), (unsigned long long)(o[12] & 0xFFull), (unsigned long long)(o[12] >> 32),
                mqd[uq::mqd::cp_gfx_hqd_vmid], mqd[uq::mqd::cp_gfx_hqd_active], mqd[uq::mqd::cp_gfx_hqd_rptr], mqd[uq::mqd::cp_gfx_hqd_wptr], (unsigned long long)rp,
                (unsigned long long)faults, gUq.stuck ? "; the queue may still be in the MES: no further probe this boot" : "");
    } while (false);
    o[2] = result;
    OSCompareAndSwap(1, 0, &gUqRunning);
    return kIOReturnSuccess;
}
