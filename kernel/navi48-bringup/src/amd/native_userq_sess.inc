// native_userq_sess.inc - roadmap-4k160 0.0.820 (C5 / K2): an application session on its own MES user queue (rules: n48_userq_sess_pure.h).
// Included by native_s1c.cpp (inside namespace amdgpu) after the page-table helpers, flush_vmid and program_root. The session's state
// (uqState ...), the per-slot blocks (gUqBlk) and the small accessors (uq_state, uq_active, uq_emitted, uq_fence, uq_retired) are
// declared right after the Session struct, because own_wait (above the page tables) needs them.
//
// Locks. The queue's ring, write counter and job buffer belong to the SESSION lock (every Submit of a session holds it). The MES API ring
// is under gRingLock (as the automatic recovery's own MES call). The page-table reserve and the block's GART bind are under gCliLock.
// Order: session lock, then gCliLock OR gRingLock, never both.

// The MES hands a queue's process one of the VMIDs 1..7 (vmid_mask_gfxhub 0xFE) and may move it; which one is not tracked: after a change
// of a queue session's page tables all seven are flushed (a spare flush is harmless), then the session's own, unused VMID.
// 904 (diagnostic; the first two queues of a boot only): a 10 ms window of the core's state, optionally the HQD queues and the hub's
// invalidation engines. Reads only, except the queue select inside cp_dump_gfx_queues_brief (under gRingLock).
static volatile uint32_t gUqDiagBudget = n48uqs::kDiagQueues;
static void uq_settle() { IOSleep(n48uqs::kSettleMs); }      // 905: see n48_userq_sess_pure.h
static void uq_diag(const char *tag, bool queues) {
    DeviceContext &dev = *gCtx->dev;
    idle_window(dev, tag, 40u, 250u);
    if (!queues) return;
    IOLockLock(gRingLock);
    cp_dump_gfx_queues_brief(dev, tag, 4u);
    IOLockUnlock(gRingLock);
    const HubContext &h = gCtx->gmc.gfxhub;
    const uint32_t req0 = SOC15_REG_OFFSET_BIDX(dev, h.ip, h.base_idx, h.vm_invalidate_eng0_req), ack0 = SOC15_REG_OFFSET_BIDX(dev, h.ip, h.base_idx, h.vm_invalidate_eng0_ack);
    for (uint32_t e = 0; e < 18u; e++) {
        const uint32_t rq = RREG32(dev, req0 + e * h.eng_distance), ak = RREG32(dev, ack0 + e * h.eng_distance);
        if (rq != 0u || ak != 0u) N1C_LOG("uqdiag [%s] gfxhub invalidate engine %u: REQ %#010x ACK %#010x", tag, e, rq, ak);
    }
    for (uint32_t v = 0; v < 16u; v++) {
        const uint32_t c = RREG32(dev, ctx_regs(v).cntl);
        if (v == 0u || (c & 1u) != 0u) N1C_LOG("uqdiag [%s] gfxhub CONTEXT%u_CNTL %#010x", tag, v, c);
    }
}
static uint32_t uq_flush_mes_vmids() {
    for (uint32_t v = 1u; v <= 7u; v++) { const uint32_t f = flush_vmid(v); if (f != kOk) return f; }
    return kOk;
}
// 0.0.944: the session's own VMID (a static slot). An extended slot has none: only the MES' VMIDs can hold its translations.
static uint32_t uq_flush_own(const Session *s) {
    return n48native::g2::slot_static(s->slot) ? flush_vmid(s->vmid) : kOk;
}
// Every TLB flush for a SESSION's address space goes through here (it was flush_vmid(s->vmid) until 0.0.819).
static uint32_t sess_flush(Session *s) {
    if (n48uqs::had_queue(uq_state(s))) { const uint32_t f = uq_flush_mes_vmids(); if (f != kOk) return f; }
    return uq_flush_own(s);
}
static inline void uq_note_progress(Session *s, uint64_t re, uint64_t now) {
    if (__atomic_load_n(&s->uqLastRetired, __ATOMIC_ACQUIRE) != re) {
        __atomic_store_n(&s->uqLastRetired, re, __ATOMIC_RELEASE);
        __atomic_store_n(&s->uqProgressNs, now, __ATOMIC_RELEASE);
    }
}
static inline bool uq_is_stalled(Session *s, uint64_t re, uint64_t em, uint64_t now) {
    return n48uqs::stalled(re, em, now, n48uqs::check_from(__atomic_load_n(&s->uqProgressNs, __ATOMIC_ACQUIRE), __atomic_load_n(&s->uqCheckNs, __ATOMIC_ACQUIRE)), n48uqs::kStallNs);   // 0.0.822: 1.5 s, and since the last look at the pipe
}

// The queue's fence did not move for kHangNs with work pending: THIS session is poisoned and its queue leaves the MES (RESET
// reset_queue_only, then REMOVE_QUEUE, as mes_userq_reset_hw). The kernel ring, the hang latch and every other session are not touched.
// One thread runs it (CAS); the others see the poison. Never called with gRingLock or gCliLock held.
static void uq_stall(Session *s, const char *where) {
    if (!OSCompareAndSwap(0, 1, &s->uqStalling)) return;
    __atomic_store_n(&s->poisoned, 1u, __ATOMIC_SEQ_CST);
    DeviceContext &dev = *gCtx->dev;
    const uint32_t db = s->uqDoorbell;
    const uint64_t em = uq_emitted(s), re = uq_retired(s);
    kern_return_t rr = kIOReturnNotReady, rm = kIOReturnNotReady;
    if (!hung_now() && !mes_timeout_seen()) {
        IOLockLock(gRingLock);
        rr = mes_reset_user_queue(dev, gCtx->mes, kMESQueueType_GFX, db);
        if (rr != kIOReturnTimeout) rm = mes_remove_user_queue(dev, gCtx->mes, kMESQueueType_GFX, db, gUqBlk[s->slot].mc + (uint64_t)n48userq::kPgGangCtx * kPage);
        IOLockUnlock(gRingLock);
    }
    const bool gone = rm == kIOReturnSuccess;
    if (!gone) gUqBlk[s->slot].stuck = true;
    __atomic_store_n(&s->uqState, gone ? (uint32_t)n48uqs::kRemoved : (uint32_t)n48uqs::kStuck, __ATOMIC_RELEASE);
    const uint64_t n = __atomic_add_fetch(&gUqStalls, 1ull, __ATOMIC_RELAXED);
    uint32_t strikes = 0;
    if (__atomic_load_n(&s->app, __ATOMIC_ACQUIRE)) strikes = n48native::g4::strike_add(gStrikes, s->appKey);
    N1C_LOG("userq: STALL #%llu (%s): slot %u session %u doorbell %#x: fence at %llu of %llu: the session is poisoned; RESET %#x, REMOVE_QUEUE %#x: %s; "
            "strike %u for its name. The kernel ring and the other sessions are not involved",
            (unsigned long long)n, where, s->slot, s->id, db, (unsigned long long)re, (unsigned long long)em, rr, rm,
            gone ? "its queue is out of the MES" : "the MES did NOT confirm the removal (the queue's memory is kept, the slot will be DEAD)", strikes);
}

// 0.0.821 (C5 / K3): a reset happened (or the pipe is given time): the kernel ring's hang clock and every queue's check time start again.
static void uq_restart_clocks(uint64_t now) {
    if (gHangLock != nullptr) {
        const uint64_t em = emitted_now(), re = retired_now(em);
        IOLockLock(gHangLock);
        gHang.lastRetired = re; gHang.tProgress = now;
        IOLockUnlock(gHangLock);
    }
    for (uint32_t k = 1u; k < kMaxSessions; k++) {
        Session *s = slot_ptr(k);
        if (s != nullptr && uq_active(s)) __atomic_store_n(&s->uqCheckNs, now, __ATOMIC_RELEASE);
    }
}
// One look at the pipe (n48uqs::unblock_decide): which user queue, if any, holds it? Called by the kernel ring's stall handler
// (kernelStalled) and by a queue session whose own clock ran out. One caller at a time (gUqArbLock); may be called with a session lock
// held, never with gCliLock, gRingLock or gHangLock. Nothing is asked of the MES (0.0.822). Returns the n48uqs::Unblock decision.
static uint32_t uq_unblock(const char *where, bool kernelStalled) {
    if (!n48uqs::sessions_on(mes_userq_mode()) || gCtx == nullptr || lazy_lock(&gUqArbLock) == nullptr) return (uint32_t)n48uqs::kUbNothing;
    IOLockLock(gUqArbLock);
    Session *pend[kMaxSessions]; uint64_t stamp[kMaxSessions]; uint32_t np = 0;
    for (uint32_t k = 1u; k < kMaxSessions; k++) {
        Session *s = slot_ptr(k);
        if (s == nullptr || !__atomic_load_n(&s->open, __ATOMIC_ACQUIRE) || !uq_active(s)) continue;
        if (n48uqs::idle(uq_retired(s), uq_emitted(s))) continue;
        pend[np] = s; stamp[np] = __atomic_load_n(&s->uqProgressNs, __ATOMIC_ACQUIRE); np++;
    }
    uint64_t now = now_ns();
    const uint64_t last = __atomic_load_n(&gUqLastResetNs, __ATOMIC_ACQUIRE);
    const bool recent = last != 0ull && now >= last && now - last < n48uqs::kGraceNs;
    const uint32_t ub = n48uqs::unblock_decide(np != 0u, recent);
    const uint64_t nth = __atomic_add_fetch(&gUqPipeChecks, 1ull, __ATOMIC_RELAXED);
    if (ub == (uint32_t)n48uqs::kUbOldest) {
        const int k = n48uqs::oldest_index(stamp, np);
        N1C_LOG("userq: pipe check #%llu (%s%s): %u user queue(s) with unfinished work; the one longest without progress (slot %u, session %u, %llu ms) is stalled; the kernel ring is not blamed",
                (unsigned long long)nth, where, kernelStalled ? ", kernel ring" : "", np, k >= 0 ? pend[k]->slot : 99u, k >= 0 ? pend[k]->id : 0u,
                k >= 0 && now >= stamp[k] ? (unsigned long long)((now - stamp[k]) / 1000000ull) : 0ull);
        if (k >= 0) uq_stall(pend[k], where);
        now = now_ns();
        __atomic_store_n(&gUqLastResetNs, now, __ATOMIC_RELEASE);
    }
    if (n48uqs::kernel_stands_down(ub)) uq_restart_clocks(now);
    IOLockUnlock(gUqArbLock);
    return ub;
}
// A queue session's own clock ran out (kStallNs without progress since the last look): look at the pipe. Unless the look stalled THIS
// session its check time restarts; a queue without any progress for kHardStallNs is stalled by itself.
static void uq_on_stall(Session *s, const char *where) {
    (void)uq_unblock(where, false);
    if (sess_poisoned(s)) return;
    const uint64_t now = now_ns();
    __atomic_store_n(&s->uqCheckNs, now, __ATOMIC_RELEASE);
    if (n48uqs::hard_stalled(now, __atomic_load_n(&s->uqProgressNs, __ATOMIC_ACQUIRE)) && !n48uqs::idle(uq_retired(s), uq_emitted(s))) {
        uq_stall(s, "no progress for 5 s");
        __atomic_store_n(&gUqLastResetNs, now_ns(), __ATOMIC_RELEASE);
        uq_restart_clocks(now_ns());
    }
}

// own_wait for a session that has (or had) a queue: true = its work no longer runs (retired, or the queue was removed).
static bool uq_own_wait(Session *s) {
    const uint64_t start = now_ns();
    for (;;) {
        const uint32_t st = uq_state(s);
        if (st == (uint32_t)n48uqs::kRemoved || st == (uint32_t)n48uqs::kParked) return true;   // 949: a queue is parked only when everything it held has retired
        if (st != (uint32_t)n48uqs::kActive) return false;   // kStuck
        const uint64_t em = uq_emitted(s), re = uq_retired(s), now = now_ns();
        {   // 889 (audit F1): a fence AHEAD of what was emitted is accepted as idle by the clamp; it must at least leave a trace
            static uint32_t aheadLogs;
            const uint64_t raw = uq_fence(s);
            if (n48quar::fence_ahead(raw, em) && aheadLogs < 8u) { aheadLogs++; N1C_LOG("userq: slot %u session %u: the queue's fence %llu is AHEAD of the %llu dwords emitted (taken as idle)", s->slot, s->id, (unsigned long long)raw, (unsigned long long)em); }
        }
        if (n48uqs::idle(re, em)) return true;
        if (hung_now()) return false;
        uq_note_progress(s, re, now);
        if (uq_is_stalled(s, re, em, now)) uq_on_stall(s, "idle wait");
        else if (now - start >= kWaitCapNs + kRecoverWaitNs) return false;
        wait_relax(now - start);
    }
}
// WaitSeq for a queue session: its own seqnos against its own fence page.
static IOReturn uq_wait(Session *s, uint64_t target, uint64_t timeoutNs, uint64_t out[3]) {
    uint64_t em = uq_emitted(s);
    if (!n48uqs::wait_target_ok(target, em)) return kIOReturnBadArgument;
    const uint64_t res = n48uqs::wait_target(target, em);
    const uint64_t to = wait_timeout_ns(timeoutNs), start = now_ns();
    uint64_t re = 0;
    for (;;) {
        em = uq_emitted(s); re = uq_retired(s);
        if (sess_poisoned(s)) return kIOReturnAborted;
        if (res == 0ull || re >= res) {
            if (n48uqs::idle(re, em)) {   // 0.0.988 (busy boost): the queue is idle again: its busy period is counted once
                const uint64_t st = __atomic_exchange_n(&s->uqBusyStartNs, 0ull, __ATOMIC_ACQ_REL);
                if (st != 0ull) idle_boost_note(st, now_ns());
            }
            out[0] = 0; out[1] = re; out[2] = em; return kIOReturnSuccess;
        }
        if (hung_now()) return kIOReturnAborted;
        const uint64_t now = now_ns();
        uq_note_progress(s, re, now);
        if (uq_is_stalled(s, re, em, now)) { uq_on_stall(s, "WaitSeq"); if (sess_poisoned(s)) return kIOReturnAborted; }   // 0.0.821: only the queue that holds the pipe is stalled
        const uint64_t el = now - start;
        if (el >= to) break;
        wait_relax(el);
    }
    out[0] = 1; out[1] = re; out[2] = em;
    return kIOReturnSuccess;
}

// 0.0.949: PARKING (n48_userq_sess_pure.h). Called by uq_create with `self`'s session lock held and no place free: the queue of another
// session that is idle is removed from the MES, that session is marked PARKED, and its place is taken for `self`. Another session's
// lock is only ever TRIED (two sessions parking each other cannot deadlock); a victim that is submitting, waiting or closing right
// now is simply skipped. Returns true with a place of the budget taken for `self`.
static uint64_t gUqParks, gUqUnparks, gUqParkWaits, gUqParkFails;
static bool uq_place_by_parking(Session *self) {
    DeviceContext &dev = *gCtx->dev;
    const uint64_t t0 = now_ns();
    for (;;) {
        if (uq_budget_take()) return true;            // someone closed or was parked meanwhile
        if (hung_now() || mes_timeout_seen() || sess_poisoned(self)) return false;
        const uint64_t now = now_ns(), waited = now - t0;
        Session *best = nullptr; uint64_t bestStamp = 0;
        for (uint32_t k = 1u; k < kMaxSessions; k++) {
            Session *v = slot_ptr(k);
            if (v == nullptr) continue;
            const uint64_t stamp = __atomic_load_n(&v->uqLastSubmitNs, __ATOMIC_ACQUIRE);
            if (!n48uqs::park_candidate(v == self, __atomic_load_n(&v->open, __ATOMIC_ACQUIRE), uq_active(v), sess_poisoned(v),
                                        n48uqs::idle(uq_retired(v), uq_emitted(v)), now, stamp, waited)) continue;
            if (best == nullptr || n48uqs::park_better(stamp, bestStamp)) { best = v; bestStamp = stamp; }
        }
        IOLock *const vl = best != nullptr ? __atomic_load_n(&best->lock, __ATOMIC_ACQUIRE) : nullptr;
        if (vl != nullptr && IOLockTryLock(vl)) {
            // Under the victim's lock nothing of its queue can change: decide again, then take the queue out of the MES.
            bool parked = false, stuck = false;
            if (__atomic_load_n(&best->open, __ATOMIC_ACQUIRE) && uq_active(best) && !sess_poisoned(best) && best->uqBudget &&
                n48uqs::idle(uq_retired(best), uq_emitted(best))) {
                IOLockLock(gRingLock);
                const kern_return_t rm = mes_remove_user_queue(dev, gCtx->mes, kMESQueueType_GFX, best->uqDoorbell,
                                                               gUqBlk[best->slot].mc + (uint64_t)n48userq::kPgGangCtx * kPage);
                IOLockUnlock(gRingLock);
                if (rm == kIOReturnSuccess) {
                    __atomic_store_n(&best->uqState, (uint32_t)n48uqs::kParked, __ATOMIC_RELEASE);
                    __atomic_store_n(&best->uqBase, n48uqs::base_after_park(uq_base(best), best->uqWc), __ATOMIC_RELEASE);
                    best->uqWc = 0ull;
                    best->uqBudget = false;
                    uq_budget_give();
                    parked = true;
                    const uint64_t n = __atomic_add_fetch(&gUqParks, 1ull, __ATOMIC_RELAXED);
                    if (n <= 16ull || (n & 255ull) == 0ull)
                        N1C_LOG("userq: session %u (slot %u) is PARKED: its idle queue left the MES (seqnos so far %llu) to make room for session %u (slot %u); %llu parked this boot",
                                best->id, best->slot, (unsigned long long)uq_emitted(best), self->id, self->slot, (unsigned long long)n);
                } else {
                    // As a close whose removal was not confirmed: the queue's state is unknown. Its memory is kept, the session is over.
                    stuck = true;
                    gUqBlk[best->slot].stuck = true;
                    __atomic_store_n(&best->poisoned, 1u, __ATOMIC_SEQ_CST);
                    __atomic_store_n(&best->uqState, (uint32_t)n48uqs::kStuck, __ATOMIC_RELEASE);
                    N1C_LOG("userq: parking session %u (slot %u): REMOVE_QUEUE %#x NOT confirmed: the session is poisoned, its queue memory is kept", best->id, best->slot, rm);
                }
            }
            IOLockUnlock(vl);
            if (parked) continue;          // take the place at the top of the loop
            if (stuck) { __atomic_add_fetch(&gUqParkFails, 1ull, __ATOMIC_RELAXED); return false; }
        }
        if (waited >= n48uqs::kParkGiveUpNs) {
            const uint64_t n = __atomic_add_fetch(&gUqParkFails, 1ull, __ATOMIC_RELAXED);
            if (n <= 16ull || (n & 255ull) == 0ull)
                N1C_LOG("userq: session %u (slot %u): no idle queue to park in %llu ms (every queue in the MES was busy); %llu such failures this boot",
                        self->id, self->slot, (unsigned long long)(waited / 1000000ull), (unsigned long long)n);
            return false;
        }
        __atomic_add_fetch(&gUqParkWaits, 1ull, __ATOMIC_RELAXED);
        IOSleep(n48uqs::kParkPollMs);
    }
}
// Make the session's queue (its first Submit; the session lock is held). On any failure the session stays on the kernel ring (kFallback).
static void uq_create(Session *s) {
    namespace uq = n48userq;
    DeviceContext &dev = *gCtx->dev;
    UqBlk &b = gUqBlk[s->slot];
    const uint32_t db = n48uqs::doorbell_dw_for(mes_userq_wide(), dev.doorbell.index.gfx_ring0, dev.doorbell.index.gfx_userqueue_end, s->slot);   // 0.0.945: wide = a doorbell page of its own
    bool tookBudget = false;
    const bool wasParked = uq_state(s) == (uint32_t)n48uqs::kParked;   // 0.0.949: making the queue AGAIN
    // the hub's context control as this session's own VMID carries it (read only). 0.0.944: an extended slot has no VMID: CONTEXT8's (the same geometry)
    const uint32_t cntl = RREG32(dev, ctx_regs(n48native::g2::slot_static(s->slot) ? s->vmid : kNativeVmid).cntl);
    const char *why = nullptr;
    bool mapped = false;
    kern_return_t add = kIOReturnNotReady;
    do {
        if (db == 0u || (uint64_t)db * 4u + 8u > dev.bar2Size) { why = "no doorbell"; break; }
        if (!ctx_geometry_ok(cntl)) { why = "context geometry"; break; }
        if (b.stuck || mes_timeout_seen() || hung_now()) { why = "the slot's queue memory is held by an unconfirmed removal, or the MES / GPU is not answering"; break; }
        if (va_overlap(s->maps, s->mapsHi, n48uqs::kVaLo, n48uqs::kVaHi - n48uqs::kVaLo) >= 0) { why = "a user mapping sits in the reserved range"; break; }
        // 0.0.945: one place of the queue budget (an extended slot's session reserved its own at the open)
        if (!s->uqBudget) {
            // 0.0.949: no free place = another session's idle queue is parked and its place taken (uq_place_by_parking).
            if (!uq_budget_take() && !uq_place_by_parking(s)) { why = "every place in the MES is taken by a queue that is busy (or cannot be parked)"; break; }
            s->uqBudget = true; tookBudget = true;
        }
        bool ok = true;
        IOLockLock(gCliLock);
        if (!b.mem.valid()) {
            uint64_t mc = 0;
            if (sysmem_alloc(b.mem, (uint64_t)uq::kBlockPages * kPage, kPage) != kIOReturnSuccess || !b.mem.valid()) { sysmem_free(b.mem); ok = false; }
            else if (gmc_bind_existing(dev, gCtx->gmc, b.mem.bus, (uint64_t)uq::kBlockPages * kPage, &mc) != kIOReturnSuccess || mc == 0ull) { sysmem_free(b.mem); ok = false; }
            else b.mc = mc;
        }
        if (ok) {
            memset(b.mem.cpu, 0, (size_t)uq::kBlockPages * kPage);   // nothing reads it: the previous queue of this slot was removed (or there was none)
            PtMem mem{ s };
            const uint64_t lf = leaf_flags(N48N_VM_PAGE_READABLE | N48N_VM_PAGE_WRITEABLE | N48N_VM_PAGE_EXECUTABLE, false, true);   // system pages, as a GTT BO
            const uint64_t bus = b.mem.bus;
            uint32_t mr = pt_map(s->rootPa, n48uqs::kVaRing, uq::kRingPages, bus + (uint64_t)uq::kPgRing * kPage, lf, mem);
            mapped = true;   // from here the reserved range may hold leaves: undone below on failure
            if (mr == kOk) mr = pt_map(s->rootPa, n48uqs::kVaRptr, 1ull, bus + (uint64_t)uq::kPgRptr * kPage, lf, mem);
            if (mr == kOk) mr = pt_map(s->rootPa, n48uqs::kVaWptr, 1ull, bus + (uint64_t)uq::kPgWptr * kPage, lf, mem);
            if (mr == kOk) mr = pt_map(s->rootPa, n48uqs::kVaShadow, uq::kShadowPages, bus + (uint64_t)uq::kPgShadow * kPage, lf, mem);
            if (mr == kOk) mr = pt_map(s->rootPa, n48uqs::kVaCsa, 1ull, bus + (uint64_t)uq::kPgCsa * kPage, lf, mem);
            ok = mr == kOk;
        }
        IOLockUnlock(gCliLock);
        if (!ok) { why = "memory or page tables"; break; }
        amdgpu_hdp_flush(dev);
        const bool diag = __atomic_load_n(&gUqDiagBudget, __ATOMIC_ACQUIRE) != 0u;      // 904
        if (diag) { __atomic_sub_fetch(&gUqDiagBudget, 1u, __ATOMIC_RELAXED); uq_diag("create: before the flushes", true); }
        uq_settle();
        if (uq_flush_mes_vmids() != kOk) { why = "TLB flush"; break; }
        if (diag) uq_diag("create: after the flushes of VMID 1..7", false);
        uq_settle();
        if (uq_flush_own(s) != kOk) { why = "TLB flush"; break; }
        if (diag) uq_diag("create: after the flush of the session VMID", false);
        uq_settle();
        GfxUserqMqdIn mq {};
        mq.mqd_mc = b.mc + (uint64_t)uq::kPgMqd * kPage; mq.ring_va = n48uqs::kVaRing; mq.rptr_va = n48uqs::kVaRptr; mq.wptr_va = n48uqs::kVaWptr;
        mq.shadow_va = n48uqs::kVaShadow; mq.csa_va = n48uqs::kVaCsa; mq.fence_mc = b.mc + (uint64_t)uq::kPgFence * kPage;
        mq.ring_dwords = uq::kRingDwords; mq.doorbell_dw = db;
        if (cp_gfx_userq_mqd_fill(reinterpret_cast<uint32_t *>(static_cast<uint8_t *>(b.mem.cpu) + (size_t)uq::kPgMqd * kPage), mq) != kIOReturnSuccess) { why = "MQD"; break; }
        sysmem_wmb();
        amdgpu_hdp_flush(dev);
        MESUserQueueInput in {};
        in.process_id = n48uqs::pasid_of(s->id); in.page_table_base_addr = s->rootPa | kPteValid; in.process_va_end = kMaxPfn - 1ull;
        in.process_context_addr = b.mc + (uint64_t)uq::kPgProcCtx * kPage; in.gang_context_addr = b.mc + (uint64_t)uq::kPgGangCtx * kPage;
        in.mqd_addr = mq.mqd_mc; in.wptr_mc_addr = b.mc + (uint64_t)uq::kPgWptr * kPage; in.doorbell_offset = db;
        in.vm_context_cntl = cntl; in.queue_size_dw = uq::kRingDwords; in.priority = uq::kPriorityNormal;
        IOLockLock(gRingLock);
        add = mes_add_user_gfx_queue(dev, gCtx->mes, in);
        IOLockUnlock(gRingLock);
        if (diag) uq_diag(add == kIOReturnSuccess ? "create: after ADD_QUEUE acked" : "create: after ADD_QUEUE NOT acked", true);
        if (add == kIOReturnSuccess) uq_settle();      // before the session's first doorbell on the new queue
        if (add != kIOReturnSuccess) { why = "the MES did not acknowledge ADD_QUEUE"; if (add == kIOReturnTimeout) b.stuck = true; break; }
        s->uqDoorbell = db; s->uqPasid = in.process_id; s->uqWc = 0ull;
        __atomic_store_n(&s->uqEmitted, uq_base(s), __ATOMIC_RELEASE);        // 949: 0 for a first queue; after a park the seqnos go on from the base
        __atomic_store_n(&s->uqLastRetired, uq_base(s), __ATOMIC_RELEASE);
        __atomic_store_n(&s->uqLastSubmitNs, now_ns(), __ATOMIC_RELEASE);
        __atomic_store_n(&s->uqProgressNs, now_ns(), __ATOMIC_RELEASE);
        __atomic_store_n(&s->uqCheckNs, 0ull, __ATOMIC_RELEASE);
        __atomic_store_n(&s->uqState, (uint32_t)n48uqs::kActive, __ATOMIC_RELEASE);
        const uint64_t n = __atomic_add_fetch(&gUqCreated, 1ull, __ATOMIC_RELAXED);
        if (wasParked) {
            const uint64_t u = __atomic_add_fetch(&gUqUnparks, 1ull, __ATOMIC_RELAXED);
            if (u <= 16ull || (u & 255ull) == 0ull)
                N1C_LOG("userq: session %u (slot %u) has its queue back (seqnos go on from %llu); %llu queues made again this boot, %llu parked", s->id, s->slot,
                        (unsigned long long)uq_base(s), (unsigned long long)u, (unsigned long long)__atomic_load_n(&gUqParks, __ATOMIC_RELAXED));
            return;
        }
        N1C_LOG("userq: session %u (slot %u, application key %#llx) now runs on its OWN queue #%llu: doorbell %#x, PASID %#x, block mc %#llx, root pa %#llx, ring at va %#llx (%u dwords); budget %u of %u%s",
                s->id, s->slot, (unsigned long long)s->appKey, (unsigned long long)n, db, in.process_id, (unsigned long long)b.mc, (unsigned long long)s->rootPa,
                (unsigned long long)n48uqs::kVaRing, uq::kRingDwords, __atomic_load_n(&gUqBudgetUsed, __ATOMIC_ACQUIRE), n48uqs::queue_budget(mes_userq_wide()), mes_userq_wide() ? " (wide)" : "");
        return;
    } while (false);
    if (mapped) {   // leave no leaf of the kernel block in the session's address space
        PtMem mem{ s };
        IOLockLock(gCliLock);
        pt_unmap(s->rootPa, n48uqs::kVaLo, (n48uqs::kVaHi - n48uqs::kVaLo) / kPage, mem);
        IOLockUnlock(gCliLock);
        amdgpu_hdp_flush(dev);
        (void)uq_flush_mes_vmids(); (void)uq_flush_own(s);
    }
    if (tookBudget && !b.stuck) { uq_budget_give(); s->uqBudget = false; }   // 0.0.945: no queue was made: the place taken above goes back (not after an ADD_QUEUE timeout)
    if (wasParked && !b.stuck) {   // 0.0.949: it stays PARKED (its seqnos are the queue's): this Submit fails, the next one tries again
        static uint64_t stays;   // racing writers may lose a count: a log limiter only
        if (++stays <= 16ull || (stays & 255ull) == 0ull)
            N1C_LOG("userq: session %u (slot %u) stays parked: %s (ADD_QUEUE %#x); %llu such Submits this boot", s->id, s->slot, why ? why : "?", add, (unsigned long long)stays);
        return;
    }
    __atomic_store_n(&s->uqState, (uint32_t)n48uqs::kFallback, __ATOMIC_RELEASE);
    __atomic_add_fetch(&gUqFallbacks, 1ull, __ATOMIC_RELAXED);
    N1C_LOG("userq: session %u (slot %u) %s: %s (ADD_QUEUE %#x, doorbell %#x, context control %#x)", s->id, s->slot,
            n48native::g2::slot_static(s->slot) ? "stays on the kernel ring" : "has NO queue (an extended slot: its Submits are refused)", why ? why : "?", add, db, cntl);
}
// Called by n1c_submit with the session lock held: true = this Submit goes to the session's own queue.
static bool uq_try(Session *s) {
    const uint32_t st = uq_state(s);
    if (st == (uint32_t)n48uqs::kActive) return true;
    if (st == (uint32_t)n48uqs::kParked) {   // 0.0.949: its queue was parked while it was idle: make it again
        if (sess_poisoned(s)) return false;
        uq_create(s);
        return uq_active(s);
    }
    if (st != (uint32_t)n48uqs::kNone) return false;
    static uint64_t mtlKey;   // the key of the name "mtl" (idempotent)
    if (mtlKey == 0ull) mtlKey = n48a_comm_key("mtl");
    const bool app = __atomic_load_n(&s->app, __ATOMIC_ACQUIRE);
    if (!n48uqs::eligible(mes_userq_mode(), s->ws, app, app && s->appKey == mtlKey, __atomic_load_n(&s->emitted, __ATOMIC_ACQUIRE) != 0ull, sess_poisoned(s))) return false;
    uq_create(s);
    return uq_active(s);
}
// One Submit on the session's own queue (session lock held). The seqno is the queue's write counter after the job.
static uint32_t uq_submit(Session *s, const uint64_t *va, const uint32_t *by, uint32_t nIbs, uint64_t *seqOut) {
    namespace uq = n48userq;
    DeviceContext &dev = *gCtx->dev;
    UqBlk &b = gUqBlk[s->slot];
    uint32_t *const job = gUqJob[s->slot];
    const uint32_t n = n48uqs::job_build(job, n48uqs::kJobMaxDwords, va, by, nIbs, (mes_ws_prio() & 2u) != 0u);
    if (n == 0u) return (uint32_t)kIOReturnInternalError;
    const uint64_t t0 = now_ns();
    for (;;) {   // room in the queue's ring
        const uint64_t fence = uq_fence(s), now = now_ns();
        if (n48uqs::ring_room(s->uqWc, fence, n, uq::kRingDwords)) break;
        if (sess_poisoned(s) || !uq_active(s)) return kAborted;
        const uint64_t em = uq_emitted(s), re = uq_retired(s);   // 949: seqnos (base + counter), not the raw fence
        uq_note_progress(s, re, now);
        if (uq_is_stalled(s, re, em, now)) { uq_on_stall(s, "ring space"); if (sess_poisoned(s)) return kAborted; }
        if (now - t0 >= kWaitCapNs) return kTimeout;
        wait_relax(now - t0);
    }
    if (!uq_active(s)) return kAborted;   // a wait of another thread stalled this session meanwhile
    const uint64_t em0 = uq_emitted(s);
    if (n48uqs::idle(uq_retired(s), em0)) {   // an idle queue becomes busy: the stall clock starts here
        const uint64_t nowBusy = now_ns();
        __atomic_store_n(&s->uqProgressNs, nowBusy, __ATOMIC_RELEASE);
        __atomic_store_n(&s->uqBusyStartNs, nowBusy, __ATOMIC_RELEASE);   // 0.0.988: ... and the busy period the boost counts
    }
    uint32_t *const ring = reinterpret_cast<uint32_t *>(static_cast<uint8_t *>(b.mem.cpu) + (size_t)uq::kPgRing * kPage);
    uint64_t wc = s->uqWc;
    for (uint32_t i = 0; i < n; i++) { ring[n48uqs::ring_idx(wc, uq::kRingDwords)] = job[i]; wc++; }
    s->uqWc = wc;
    const uint64_t seq = n48uqs::seq_of(uq_base(s), wc);     // 949: the session's seqno runs on across its queues
    __atomic_store_n(&s->uqEmitted, seq, __ATOMIC_RELEASE);   // BEFORE the doorbell: retired can never be seen above emitted
    __atomic_store_n(&s->uqLastSubmitNs, now_ns(), __ATOMIC_RELEASE);
    *reinterpret_cast<volatile uint64_t *>(static_cast<uint8_t *>(b.mem.cpu) + (size_t)uq::kPgWptr * kPage) = wc;
    sysmem_wmb();
    amdgpu_hdp_flush(dev);
    WDOORBELL64(dev, (uint64_t)s->uqDoorbell * 4u, wc);
    *seqOut = seq;
    return kOk;
}
// The close of a session that has (or had) a queue, after own_wait and before anything is freed: the queue leaves the MES. Returns
// whether the session's memory may go back (n48uqs::close_frees). Called without gCliLock.
static bool uq_close(Session *s, bool ownIdle) {
    const uint32_t st = uq_state(s);
    if (st != (uint32_t)n48uqs::kActive) return n48uqs::close_frees(st, ownIdle, false);
    kern_return_t rm = kIOReturnNotReady;
    const bool diag = __atomic_load_n(&gUqCreated, __ATOMIC_RELAXED) <= (uint64_t)n48uqs::kDiagQueues;      // 904: the closes of the first N queues
    if (diag) uq_diag("close: before REMOVE_QUEUE", true);
    if (ownIdle && !hung_now() && !mes_timeout_seen()) {
        IOLockLock(gRingLock);
        rm = mes_remove_user_queue(*gCtx->dev, gCtx->mes, kMESQueueType_GFX, s->uqDoorbell, gUqBlk[s->slot].mc + (uint64_t)n48userq::kPgGangCtx * kPage);
        IOLockUnlock(gRingLock);
    }
    const bool acked = rm == kIOReturnSuccess;
    if (diag) uq_diag(acked ? "close: after REMOVE_QUEUE acked" : "close: REMOVE_QUEUE not sent or not acked", true);
    if (!acked) gUqBlk[s->slot].stuck = true;
    __atomic_store_n(&s->uqState, acked ? (uint32_t)n48uqs::kRemoved : (uint32_t)n48uqs::kStuck, __ATOMIC_RELEASE);
    N1C_LOG("userq: session %u (slot %u) closes: %llu dwords of jobs, fence %llu; REMOVE_QUEUE %#x: %s", s->id, s->slot, (unsigned long long)uq_emitted(s),
            (unsigned long long)uq_fence(s), rm, acked ? "the queue is out of the MES" : "NOT confirmed (work not over, or the MES did not answer): the slot's queue memory is kept");
    return n48uqs::close_frees((uint32_t)n48uqs::kActive, ownIdle, acked);
}
