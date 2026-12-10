// ahh_sdma_stream_verbs.inc — part of AppleHardwareHook.cpp: the packet decoder for Apple's SDMA rings, the GCVM register translation, the IB fill rebase and the engine verbs (completion poke, register polls, cond-exec gate, queue programming, engine start, the ringWriteTail hook, stamp, scheduler resume, virtual space, KIQ enable).
// ---------------------------------------------------------------------------
// ONE packet decoder for every Apple SDMA ring.
//
// kSdmaStrides above is deliberately NARROW: it is the table the WRITERS
// (xlat-regs, ib-rebase, poll-neuter) walk with, and an opcode missing from it
// refuses the buffer rather than guessing a stride. The READERS need the whole
// vocabulary, because chan 13's frames have never been decoded and the point of
// `ringib` is to find out what is in them.
//
// Strides from the reference's own emitters (ref/linux-amdgpu/sdma_v7_0.c):
// COND_EXE 5 (:148-156), INDIRECT 6 (:285-292), FENCE 4, TRAP 1,
// WRITE(LINEAR) 4 + (count+1) (:944-949), REG_WRITE 3 (:1203-1211),
// COPY_LINEAR 7 + the trailing CPV byte-dword when header bit 28 is set
// (sdma_copy_linear_test's "DW7 = 0 (CPV byte)"). An opcode with no known
// stride returns 0, which every caller treats as "stop, do not guess".
static const char *sdma_opname(uint32_t op) {
    switch (op) {
        case 0:  return "NOP";
        case 1:  return "COPY";
        case 2:  return "WRITE";
        case 4:  return "INDIRECT_BUFFER";
        case 5:  return "FENCE";
        case 6:  return "TRAP";
        case 8:  return "POLL_REGMEM";
        case 9:  return "COND_EXE";
        case 11: return "CONST_FILL";
        case 12: return "PTEPDE";
        case 13: return "TIMESTAMP";
        case 14: return "REG_WRITE";
        case 16: return "GPUVM_INV";   // Named, from the drain's table (writeVMInvalidateCommand)
        default: return "?";
    }
}

// `dw3` is the packet's dword 3 and `haveDw3` says whether it was in range —
// only WRITE(LINEAR) needs it, and a truncated WRITE has no stride at all.
static uint32_t sdma_pkt_stride(uint32_t header, uint32_t dw3, bool haveDw3) {
    const uint32_t op = header & 0xFFu;
    switch (op) {
        case 0:  return 1u + ((header >> 16) & 0x3FFFu);   // NOP carries a count
        case 6:  return 1;
        case 14: return 3;
        case 5:  return 4;
        case 9:  return 5;
        case 11: return 5;
        case 8:  return 6;
        case 4:  return 6;
        case 12: return 10;
        // TIMESTAMP and GPUVM_INV from APPLE'S OWN EMITTERS, the table the drain walks every Apple SDMA IB
        // with (sdma_drain_xlat.h:145/:149: writeGetGlobalTimestampCommand @0xbe236cc `movl $0x20d` ... `movl $0x3,%eax`;
        // writeVMInvalidateCommand @0xbe234d8 `movl $0x10` ... @0xbe2350c `movl $0x4,%r15d`). This reader said 4 for every
        // TIMESTAMP - wrong for Apple's GET_GLOBAL form, so every walk past one was DESYNCED - and had no stride for opcode 16
        // at all, so `rw1`'s G5 scan stopped in 110 of 201 IBs, every stop on header 0x00000010. Only the exact forms
        // Apple emits are given a stride; any other sub-op still stops, named, rather than being guessed.
        case 13: return header == 0x0000020Du ? 3u : 0u;
        case 16: return header == 0x00000010u ? 4u : 0u;
        case 1:  return 7u + ((header >> 28) & 1u);
        case 2:  return haveDw3 ? (4u + dw3 + 1u) : 0u;
        default: return 0;
    }
}
static inline uint32_t sdma_pkt_stride_buf(const uint32_t *d, uint32_t i, uint32_t n) {
    return sdma_pkt_stride(d[i], (i + 3 < n) ? d[i + 3] : 0u, i + 3 < n);
}

// Every Apple SDMA ring, identified by the slot-36 record. Defined with
// the takeover further down; forward-declared here because `xlat-regs` and
// `poll-neuter` now walk ALL of them instead of chan 14 alone, and a walker that
// guessed which channels were SDMA would sooner or later walk Apple's PM4 GFX
// ring with an SDMA stride table.
struct AppleSdmaChan {
    uint32_t chanId { 0 };
    void    *chan   { nullptr };
    void    *ring   { nullptr };
    uint32_t queue  { 0 };      // Apple's queue TYPE, from the record
    uint32_t inst   { 0 };
    uint64_t ringGpu{ 0 };
    uint64_t wptr   { 0 };
};
static uint32_t sdma_enumerate_apple_rings(AppleSdmaChan *out, uint32_t max,
                                           const char *tag);

// ---------------------------------------------------------------------------
//: Apple emits GCVM register numbers from the gfx10.3 layout. gfx12's
// GCVM block sits 0x28 dwords HIGHER, so every GCVM access Apple makes through
// the SDMA stream lands 0x28 low -- on a VALID register, which is why nothing
// faults and nothing looks wrong, but never the intended one.
//
// Submission 5 writes CONTEXT2's page-table base/start/end and INVALIDATE_ENG6's
// REQ (VMID 2), then polls ENG6_ACK for bit 2. Mis-numbered, the ACK it polls
// belongs to an engine whose REQ it never wrote, so the poll never completes and
// the queue wedges with RPTR frozen.
//
// This is deliberately NOT part of hw_hook_rebase_ib_fills' pass 2: REG_WRITE is
// marked hasAddr=false so the ADDRESS rule can never reach it, and operand
// [2] there is DATA -- Apple writes 0x3d6c00000 as a lo/hi pair. Only operand
// [1] is ever touched here.
//
// GUARD, both sides -- a target-only whitelist is NOT safe:
//   (a) target = src + 0x28 must land in the gfx12 GCVM context/invalidate
//       cluster, and
//   (b) src must not be one of the 8 GCMC_VM aperture registers. Their targets
//       ARE legitimately whitelisted (they shift onto INVALIDATE_ENG*_SEM), but
//       redirecting a live memory-controller aperture write is what hard-hung
//       this machine on 0.0.52. Verified: with (b) in place, 0 GCMC,
//       0 SDMA and 0 non-GCVM sources are accepted, across every register in
//       gc_12_0_0_offset.h, with zero disagreement against the full 202-member
//       whitelist.
// M4-WS-VMID-VALID: GCVM page-table-base writes xlatregs converted this boot. The drain's race record cannot see them, so the
// VALID-bit write refuses (writer unknown) if this is ever non-zero. Counting only: xlatregs' output is unchanged.
static volatile uint64_t gXlatRegsPtBaseWrites { 0 };
// kGcvmShift, the GCVM target/source ranges, kGcvmCtx2PtBaseLo and gcvm_translatable() MOVED
// verbatim to sdma_drain_xlat.h, shared with the drain.

// Idempotency. Translated and untranslated operands are BOTH in range --
// the cluster is 0xca wide and the shift only 0x28 -- so membership can never
// distinguish them and a second run would double-shift. rebaseib's "already
// rebased" test works only because arena and arena+fb_start are disjoint; there
// is no disjointness here, so an explicit per-boot record is required.
static constexpr unsigned kXlatMax = 256;  // Up to 8 rings' worth of IBs (0.0.212: was 64)
static struct { uint64_t ib; bool used; } gXlatDone[kXlatMax];
static uint32_t gXlatCount { 0 };
static bool xlat_seen(uint64_t ib) {
    for (uint32_t i = 0; i < gXlatCount; i++)
        if (gXlatDone[i].used && gXlatDone[i].ib == ib) return true;
    return false;
}

uint32_t hw_hook_translate_gcvm_regs() {
    if (!gHardware) { HWLOG("xlat-regs: no Hardware pointer"); return 0; }
    const uint32_t gcBase = navi48_gc_base();
    if (gcBase == 0) { HWLOG("xlat-regs: GC base unresolved - REFUSING"); return 0; }
    HWLOG("xlat-regs: GC base %#06x; shift +%#x; target [%#06x..%#06x]+[%#06x..%#06x]; "
          "source exclusion [%#06x..%#06x]",
          gcBase, kGcvmShift, kGcvmT0Lo, kGcvmT0Hi, kGcvmT1Lo, kGcvmT1Hi, kGcmcXLo, kGcmcXHi);

    // The PTEPDE pass needs the arena bounds, derived exactly the way
    // ib-rebase derives them, so "is this dword a page-table entry of Apple's"
    // is answered by the same measured range and never by a literal.
    uint64_t fbStart = 0, vramSize = 0;
    if (!navi48_vram_aperture(fbStart, vramSize)) {
        HWLOG("xlat-regs: VRAM aperture unknown - REFUSING (nothing written)");
        return 0;
    }
    const uint64_t arenaTop = vramSize - amdgpu::kVramHiTailReserve;
    const uint64_t arenaBot = arenaTop - kAppleArenaSize;
    HWLOG("xlat-regs: Apple page-table arena [%#llx..%#llx); PTEPDE entries whose "
          "destination lands inside it are re-encoded gfx10 -> gfx12 "
          "(root PDE hi %#010x -> %#010x, TF pointer hi %#010x -> 0, leaf hi |= "
          "%#010x with MTYPE moved to 55:54)",
          (unsigned long long)arenaBot, (unsigned long long)arenaTop,
          kPteHiRootG10, kPteHiRootG12, kPteHiTfG10, kPteHiIsPte);

    uint32_t total = 0, ibsDone = 0, ibsSkipped = 0, excluded = 0, basesValidated = 0;
    uint32_t ibsSeen = 0, ibsOverCap = 0, ibsUnreadable = 0;
    uint32_t ibsRefused = 0, ringsWalked = 0;
    XlatPteStats pst {};
    uint32_t pteBit58 = 0;   // D3 (0.0.417, ): translated leaves whose source entry bit 58 was set

    // EVERY Apple SDMA ring, not chan 14 alone. Idempotent per IB
    // (gXlatDone, keyed by IB address), so re-running after another ring fills
    // is safe and cheap.
    AppleSdmaChan rings[8] {};
    const uint32_t nRings = sdma_enumerate_apple_rings(rings, 8, "xlat-regs");
    if (nRings == 0) { HWLOG("xlat-regs: no Apple SDMA ring - REFUSING"); return 0; }

    for (uint32_t ri = 0; ri < nRings; ri++) {
        void *chan = rings[ri].chan;
        void *ring = rings[ri].ring;
        const uint32_t chanId = rings[ri].chanId;
        (void)chan;
        char *r = reinterpret_cast<char *>(ring);
        const uint64_t wptr = *reinterpret_cast<volatile uint64_t *>(r + 0x58);
        void *cpu = *reinterpret_cast<void *volatile *>(r + kRingCpuBufOff);
        if (!wptr || !cpu || reinterpret_cast<uintptr_t>(cpu) < kKernelHalfBase) {
            HWLOG("xlat-regs: chan %u ring empty or unmapped - skipping", chanId);
            continue;
        }
        ringsWalked++;
        const volatile uint32_t *d = reinterpret_cast<const volatile uint32_t *>(cpu);
        bool ringShort = false;   // Logged by the helper; renderxlat refuses on the same condition
        const uint32_t n = apple_ring_scan_len(r, wptr, "xlat-regs", chanId, ringShort);

        for (uint32_t i = 0; i + 3 < n; i++) {
            if ((d[i] & 0xFF) != 4) continue;                    // INDIRECT
            const uint64_t ib = ((uint64_t)d[i + 2] << 32) | d[i + 1];
            const uint32_t szDw = d[i + 3];
            if (ib == 0 || szDw == 0) continue;
            ibsSeen++;
            if (szDw > kSdmaIbMaxDwords) {
                ibsOverCap++;
                HWLOG("xlat-regs: chan %u IB %#llx is %u dwords, over the %u-dword IB cap - SKIPPED, NOT translated",
                      chanId, (unsigned long long)ib, szDw, kSdmaIbMaxDwords);
                continue;
            }
            if (xlat_seen(ib)) { ibsSkipped++; continue; }       // idempotency

            uint32_t *buf = sdma_ib_scratch(kIbSlotXlat);
            if (!buf) { HWLOG("xlat-regs: IOMalloc of the %u-dword IB buffer failed - REFUSING", kSdmaIbMaxDwords); return 0; }
            const uint32_t bytes = szDw * 4u;
            if (!navi48_gart_read_range(ib, buf, bytes)) {
                ibsUnreadable++;
                HWLOG("xlat-regs: cannot read IB %#llx (%u dw) - SKIPPING",
                      (unsigned long long)ib, szDw);
                continue;
            }

            uint32_t hits = 0;
            bool bad = false;
            for (uint32_t k = 0; k < szDw; ) {
                const uint32_t op = buf[k] & 0xFF;
                const SdmaStride *st = sdma_stride_for(op);
                if (!st) {
                    // Refuse THIS IB, not the whole run. Nothing has
                    // been written back yet (buf is ours), and abandoning every
                    // other ring because one IB carries an opcode the WRITER's
                    // table does not know would be a worse trade. `ringib`
                    // decodes such a buffer read-only.
                    HWLOG("xlat-regs: chan %u IB %#llx dw %u unknown op %#x (%s) - "
                          "REFUSING THIS IB (nothing written to it)",
                          chanId, (unsigned long long)ib, k, op, sdma_opname(op));
                    bad = true; break;
                }
                if (k + st->dwords > szDw) {
                    HWLOG("xlat-regs: chan %u IB %#llx dw %u runs past the end - "
                          "REFUSING THIS IB", chanId, (unsigned long long)ib, k);
                    bad = true; break;
                }
                if (op == 14) {                       // REG_WRITE: [1] is a DWORD INDEX (Apple form)
                    // SDMA 7 silently ignores Apple's SRBM_WRITE form
                    // (header 0xf000000e + dword index). The form the engine honours is
                    // Linux's v7 register write: header 0x0000000e + BYTE offset. Convert
                    // exactly the packets whose register we translate; every other
                    // Apple-form write stays the harmless no-op it is today. A header of
                    // 0x0000000e means already converted (idempotent).
                    if (buf[k] != 0x0000000eu) {
                        const uint32_t abs = buf[k + 1];
                        if (abs > gcBase) {
                            const uint32_t ip = abs - gcBase;
                            if (gcvm_translatable(ip)) {
                                buf[k]     = 0x0000000eu;
                                buf[k + 1] = (abs + kGcvmShift) << 2;
                                // Bit 0 of GCVM_CONTEXT*_PAGE_TABLE_BASE_-
                                // ADDR_LO32 is the context's VALID bit — upstream
                                // amdgpu_gmc_pd_addr ORs AMDGPU_PTE_VALID into the
                                // PD base, and our own CONTEXT0 carries it
                                // (0x00f80001,). Apple writes the bare base
                                // (0xd6c00000, r21), which is a page-directory
                                // pointer the walker is told is not there.
                                if (ip + kGcvmShift >= kGcvmCtxPtBaseLo0 && ip + kGcvmShift < kGcvmCtxPtBaseLo0 + 32u)
                                    gXlatRegsPtBaseWrites++;   // M4-WS-VMID-VALID: a base writer outside the drain's race record
                                if (ip + kGcvmShift == kGcvmCtx2PtBaseLo &&
                                    (buf[k + 2] & 1u) == 0) {
                                    buf[k + 2] |= 1u;
                                    basesValidated++;
                                }
                                hits++;
                            }
                            else if (ip >= kGcmcXLo && ip <= kGcmcXHi) excluded++;
                        }
                    }
                } else if (op == 12) {
                    // Apple's page-table ENTRIES, gfx10 -> gfx12.
                    if (ptepde_to_gfx12(&buf[k], arenaBot, arenaTop, pst, &pteBit58)) hits++;
                } else if (op == 8 && !sdma_poll_is_memory(buf[k])) {
                    const uint32_t abs = buf[k + 1] >> 2;         // POLL_REGMEM: [1] is reg<<2
                    if (abs > gcBase) {
                        const uint32_t ip = abs - gcBase;
                        if (gcvm_translatable(ip)) {
                            buf[k + 1] = (abs + kGcvmShift) << 2; hits++;
                        } else if (ip >= kGcmcXLo && ip <= kGcmcXHi) excluded++;
                    }
                }
                k += st->dwords;
            }

            if (bad) { ibsRefused++; continue; }
            if (hits == 0) { ibsSkipped++; continue; }

            if (!navi48_gart_write_range(ib, buf, bytes)) {
                HWLOG("xlat-regs: write-back to IB %#llx FAILED - it may now be PARTIALLY "
                      "modified; do NOT enable the queue", (unsigned long long)ib);
                return 0;
            }
            uint32_t *back = sdma_ib_scratch(kIbSlotXlatBack);
            if (!back) { HWLOG("xlat-regs: IOMalloc of the read-back buffer failed - do NOT enable the queue"); return 0; }
            if (!navi48_gart_read_range(ib, back, bytes)) {
                HWLOG("xlat-regs: read-back of %#llx FAILED - do NOT enable the queue",
                      (unsigned long long)ib);
                return 0;
            }
            uint32_t good = 0;
            for (uint32_t k = 0; k < szDw; ) {
                const uint32_t op = back[k] & 0xFF;
                const SdmaStride *st = sdma_stride_for(op);
                if (!st) break;
                uint32_t abs = 0; bool have = false;
                if (op == 14)                                   { abs = (back[k] == 0x0000000eu) ? (back[k + 1] >> 2) : back[k + 1]; have = true; }
                else if (op == 8 && !sdma_poll_is_memory(back[k])) { abs = back[k+1] >> 2; have = true; }
                else if (op == 12) {
                    // A PTEPDE is verified by re-reading the flags the engine
                    // will actually consume: a converted entry is either a leaf
                    // with P set, the gfx12 root PDE, or a bare-VALID pointer.
                    const uint64_t pdst = ((uint64_t)back[k + 2] << 32) | back[k + 1];
                    const uint32_t flo = back[k + 3], fhi = back[k + 4];
                    if (pdst >= arenaBot && pdst < arenaTop &&
                        ((fhi & kPteHiIsPte) || fhi == kPteHiRootG12 ||
                         (flo == 1 && fhi == 0) || (flo == 0 && fhi == 0)))
                        good++;
                }
                if (have && abs > gcBase) {
                    const uint32_t t = abs - gcBase;
                    if ((t >= kGcvmT0Lo && t <= kGcvmT0Hi) || (t >= kGcvmT1Lo && t <= kGcvmT1Hi)) good++;
                }
                k += st->dwords;
            }
            if (gXlatCount < kXlatMax) gXlatDone[gXlatCount++] = { ib, true };
            HWLOG("xlat-regs: chan %u IB %#llx (%u dw): %u operand(s) translated, %u "
                  "now land in the gfx12 GCVM cluster or read back as gfx12 "
                  "page-table entries", chanId, (unsigned long long)ib, szDw, hits, good);
            total += hits; ibsDone++;
        }
    }

    HWLOG("xlat-regs: %u Apple SDMA ring(s) walked — %u IB(s) translated, %u skipped "
          "(already done or nothing to do), %u refused (unknown opcode), "
          "%u operand(s) moved, %u MC-aperture source(s) deliberately left alone, "
          "%u CONTEXT2 page-table base(s) given the VALID bit",
          ringsWalked, ibsDone, ibsSkipped, ibsRefused, total, excluded, basesValidated);
    HWLOG("xlat-regs: IB count check (0.0.212): %u INDIRECT(s) seen = %u translated + %u skipped + %u refused + "
          "%u unreadable + %u over the %u-dword cap -> %s", ibsSeen, ibsDone, ibsSkipped, ibsRefused, ibsUnreadable,
          ibsOverCap, kSdmaIbMaxDwords,
          (ibsDone + ibsSkipped + ibsRefused + ibsUnreadable + ibsOverCap == ibsSeen) ? "adds up" : "DOES NOT ADD UP");
    HWLOG("xlat-regs: PTEPDE entries re-encoded — %u root PDE(s), %u sub-table "
          "pointer(s), %u leaf/leaves, bit58 %u (D3: gfx12 PTE DCC, report only); "
          "left alone: %u already gfx12, %u unmap(s), "
          "%u outside the arena, %u unclassified. Apple MTYPE histogram "
          "NC=%u/1=%u/2=%u/UC=%u (gfx10 UC 3 -> gfx12 MTYPE 2, this driver's "
          "proven MTYPE_GFX12_UC)",
          pst.roots, pst.l1ptrs, pst.leaves, pteBit58, pst.already, pst.unmaps,
          pst.foreign, pst.unknown,
          pst.mtype[0], pst.mtype[1], pst.mtype[2], pst.mtype[3]);
    return total;
}

uint32_t hw_hook_rebase_ib_fills() {
    if (!gHardware) { HWLOG("ib-rebase: no Hardware pointer"); return 0; }

    uint64_t fbStart = 0, vramSize = 0;
    if (!navi48_vram_aperture(fbStart, vramSize)) {
        HWLOG("ib-rebase: VRAM aperture unknown - REFUSING");
        return 0;
    }
    const uint64_t arenaTop = vramSize - amdgpu::kVramHiTailReserve;
    const uint64_t arenaBot = arenaTop - kAppleArenaSize;
    HWLOG("ib-rebase: fb_start %#llx; Apple arena [%#llx..%#llx)",
          (unsigned long long)fbStart,
          (unsigned long long)arenaBot, (unsigned long long)arenaTop);

    char  *hw       = reinterpret_cast<char *>(gHardware);
    void **channels = reinterpret_cast<void **>(hw + kHardwareChannelsOff);

    uint32_t totalRebased = 0, ibsDone = 0, ibsSkipped = 0, ibsUnreadable = 0;

    for (unsigned id = 0; id < kMaxChannels; id++) {
        void *chan = channels[id];
        if (!chan || reinterpret_cast<uintptr_t>(chan) < kKernelHalfBase) continue;
        char *c = reinterpret_cast<char *>(chan);
        if (*reinterpret_cast<uint32_t *>(c + kChannelIdOff) != 14) continue;
        void *ring = *reinterpret_cast<void **>(c + kChannelRingOff);
        if (!ring || reinterpret_cast<uintptr_t>(ring) < kKernelHalfBase) {
            HWLOG("ib-rebase: chan id 14 has no ring - REFUSING"); return 0;
        }
        char *r = reinterpret_cast<char *>(ring);
        const uint64_t wptr = *reinterpret_cast<uint64_t *>(r + 0x58);
        void *cpu = *reinterpret_cast<void **>(r + kRingCpuBufOff);
        if (!wptr || !cpu || reinterpret_cast<uintptr_t>(cpu) < kKernelHalfBase) {
            HWLOG("ib-rebase: ring empty or unmapped - REFUSING"); return 0;
        }
        const volatile uint32_t *d = reinterpret_cast<const volatile uint32_t *>(cpu);
        const uint32_t n = (wptr > kRingScanDwords) ? kRingScanDwords : (uint32_t)wptr;

        // EVERY INDIRECT, not just the first.
        for (uint32_t i = 0; i + 3 < n; i++) {
            if ((d[i] & 0xFF) != 4) continue;                    // INDIRECT
            const uint64_t ib = ((uint64_t)d[i + 2] << 32) | d[i + 1];
            const uint32_t szDw = d[i + 3];
            if (ib == 0 || szDw == 0) continue;
            if (szDw > kSdmaIbMaxDwords) {
                HWLOG("ib-rebase: IB %#llx is %u dwords, over the %u-dword IB cap - counted UNREADABLE",
                      (unsigned long long)ib, szDw, kSdmaIbMaxDwords);
                ibsUnreadable++;
                continue;
            }

            uint32_t *buf = sdma_ib_scratch(kIbSlotRebase);
            if (!buf) { HWLOG("ib-rebase: IOMalloc of the IB buffer failed - REFUSING"); return 0; }
            const uint32_t bytes = szDw * 4u;
            if (!navi48_gart_read_range(ib, buf, bytes)) {
                HWLOG("ib-rebase: cannot read IB %#llx (%u dw) - SKIPPING this IB "
                      "(the others are still processed)",
                      (unsigned long long)ib, szDw);
                ibsUnreadable++;
                continue;
            }

            // ---- pass 1: walk by stride, classify, verify ----
            uint32_t candidates = 0, already = 0, pkts = 0;
            for (uint32_t k = 0; k < szDw; ) {
                const uint32_t op = buf[k] & 0xFF;
                const SdmaStride *st = sdma_stride_for(op);
                if (!st) {
                    HWLOG("ib-rebase: IB %#llx packet at dw %u has unknown op %#x "
                          "- REFUSING (nothing written)",
                          (unsigned long long)ib, k, op);
                    return 0;
                }
                if (k + st->dwords > szDw) {
                    HWLOG("ib-rebase: IB %#llx packet at dw %u (op %#x, %u dw) runs "
                          "past the end - REFUSING (nothing written)",
                          (unsigned long long)ib, k, op, st->dwords);
                    return 0;
                }
                const bool addrHere = st->hasAddr &&
                                      (op != 8 || sdma_poll_is_memory(buf[k]));
                if (addrHere) {
                    const uint64_t a = ((uint64_t)buf[k + 2] << 32) | buf[k + 1];
                    if (a >= arenaBot && a < arenaTop)      candidates++;
                    else if (a >= fbStart + arenaBot && a < fbStart + arenaTop) already++;
                }
                pkts++;
                k += st->dwords;
            }

            if (candidates == 0) {
                HWLOG("ib-rebase: IB %#llx (%u dw, %u packet(s)): nothing to rebase "
                      "(%u already rebased) - skipping",
                      (unsigned long long)ib, szDw, pkts, already);
                ibsSkipped++;
                continue;                                  // defect 1: skip, do not refuse
            }

            HWLOG("ib-rebase: IB %#llx (%u dw, %u packet(s)) verified: %u "
                  "destination(s) inside Apple's arena, %u already rebased",
                  (unsigned long long)ib, szDw, pkts, candidates, already);

            // ---- pass 2: rebase destinations only ----
            for (uint32_t k = 0; k < szDw; ) {
                const uint32_t op = buf[k] & 0xFF;
                const SdmaStride *st = sdma_stride_for(op);
                if (st->hasAddr && (op != 8 || sdma_poll_is_memory(buf[k]))) {
                    const uint64_t a = ((uint64_t)buf[k + 2] << 32) | buf[k + 1];
                    if (a >= arenaBot && a < arenaTop)
                        buf[k + 2] = (uint32_t)((a + fbStart) >> 32);
                }
                k += st->dwords;
            }

            if (!navi48_gart_write_range(ib, buf, bytes)) {
                HWLOG("ib-rebase: write-back to IB %#llx FAILED - it may now be "
                      "PARTIALLY modified; do NOT enable the queue",
                      (unsigned long long)ib);
                return 0;
            }

            // ---- pass 3: read back and confirm ----
            uint32_t *back = sdma_ib_scratch(kIbSlotRebaseBack);
            if (!back) { HWLOG("ib-rebase: IOMalloc of the read-back buffer failed - do NOT enable the queue"); return 0; }
            if (!navi48_gart_read_range(ib, back, bytes)) {
                HWLOG("ib-rebase: read-back of %#llx failed - do NOT enable the queue",
                      (unsigned long long)ib);
                return 0;
            }
            uint32_t good = 0;
            for (uint32_t k = 0; k < szDw; ) {
                const uint32_t op = back[k] & 0xFF;
                const SdmaStride *st = sdma_stride_for(op);
                if (!st) break;
                if (st->hasAddr && (op != 8 || sdma_poll_is_memory(back[k]))) {
                    const uint64_t a = ((uint64_t)back[k + 2] << 32) | back[k + 1];
                    if (a >= fbStart && a < fbStart + vramSize) good++;
                }
                k += st->dwords;
            }
            HWLOG("ib-rebase: IB %#llx now has %u address(es) in the FB aperture "
                  "(first dst %#llx)", (unsigned long long)ib, good,
                  (unsigned long long)(((uint64_t)back[2] << 32) | back[1]));
            totalRebased += candidates;
            ibsDone++;
        }

        HWLOG("ib-rebase: %u IB(s) rebased, %u skipped, %u unreadable, %u "
              "destination(s) moved into the FB aperture",
              ibsDone, ibsSkipped, ibsUnreadable, totalRebased);
        if (ibsUnreadable) {
            HWLOG("ib-rebase: %u IB(s) COULD NOT BE READ — do NOT kick; an IB with "
                  "un-rebased destinations will fault", ibsUnreadable);
            return 0;
        }
        return (ibsDone || ibsSkipped) ? (totalRebased ? totalRebased : 1u) : 0u;
    }
    HWLOG("ib-rebase: no chan id 14 found");
    return 0;
}

// final step: ring the QUEUE1 doorbell with Apple's own wptr.
//
// `enablequeue` arms the engine but leaves WPTR=0, so the ring reads empty and
// nothing is fetched. This hands the engine the wptr Apple already wrote into
// ring+0x58, which is what makes it walk the ring: COND_EXE, then INDIRECT into
// the IB (17 rebased CONST_FILLs), then FENCE.
//
// Run `accel rebaseib` FIRST. Without it the fills still carry no MC prefix and
// the engine faults on every one of them.
// Read the dwords Apple's ring GATES ON and WRITES TO. Read-only.
//
// After the first successful kick RPTR advanced 0 -> 0x200, i.e. the
// engine consumed all 128 dwords — but nothing else moved: no new interrupts,
// Commands Completed still 0, ext_wb_rptr still 0. "Consumed" and "executed" are
// different claims, and the ring itself explains why they can differ:
//
//   [0x00] COND_EXE  addr=0x840000019c ref=1 exec_count=0x7b (123 dwords)
//   [0x0a] INDIRECT  ib=0x8400800000 size=0x55
//   [0x2b] FENCE     addr=0x8400000180 data=1
//   [0x2f] TRAP
//
// The COND_EXE packet is 5 dwords and gates the NEXT 123 — dwords 5..127, which
// covers the INDIRECT, the FENCE and the TRAP. So it gates everything. If the
// dword at 0x840000019c is not 1, the engine skips all of it and STILL advances
// RPTR to WPTR, producing exactly the signature observed.
//
// Layouts are the reference's own, not inferred (ref/linux-amdgpu/sdma_v7_0.c):
//   COND_EXE (sdma_v7_0_ring_init_cond_exec): op, addr_lo, addr_hi, 1, exec_count
//   FENCE    (sdma_v7_0_ring_emit_fence):     op|MTYPE(3), addr_lo, addr_hi, seq
//
// Both witnesses live in GART page 0x8400000000, already proven resident, so one
// pass answers both: is the gate open, and did the fence fire?
// Open the COND_EXE gate ourselves, then the ring can actually execute.
//
// measured the gate at 0x840000019c as 0 against a reference of 1, so the
// engine skips all 123 gated dwords — the INDIRECT, the FENCE and the TRAP — and
// still advances RPTR to WPTR. Everything mechanical works; Apple simply never
// commits the submission (plausibly theb AMDSWScheduler deadlock: nothing
// completes, so nothing is ever marked ready).
//
// This writes the reference value into the gate so the next kick executes the
// stream. It is deliberately forging a word Apple left clear, and that is only
// defensible because the packets behind the gate have all been decoded and
// range-checked already: 17 CONST_FILLs into VRAM proven clear of the
// PSP TMR, the IP discovery table and our own allocator, a FENCE to a resident
// GART page, and a TRAP. Nothing behind this gate can reach anything unverified.
//
// Read-modify-verify: refuses if the gate is unreadable, reports and does nothing
// if it is already open, and reads back to confirm the write landed.
// — neuter the ONE register poll that can never satisfy.
//
// Apple's submission 5 is a VM flush: nine REG_WRITEs, then
//     POLL_REGMEM  REG=0x2897  ref=0x4  mask=0x4  retry=0xfff
// It waits for bit 2 of that register. Measured directly, `reg[0x2897] = 0` and
// stays 0, because hook_setVMRegisters returns success WITHOUT writing
// so Apple's VM engine was never programmed and can never acknowledge. The engine
// waits, RPTR parks 16 dwords into submission 5, Apple asks for
// reset-hardware-and-replay (SpecialAMDKey 0x17), we decline, and Apple stops
// accepting submissions.
//
// Every OTHER poll Apple emits is ref=0, mask=0 -- (x & 0) == 0, always true
//. This rewrites the outlier into that same always-true form.
//
// WHY THIS IS BOUNDED: the nine REG_WRITEs have already executed by the time the
// poll runs, so the flush has been issued; we only decline to WAIT for an ack that
// provably cannot arrive. The poll is the last meaningful packet in its IB
// (everything after dword 0x27 is zero), and established there is no COPY
// packet anywhere, so no further Apple work is queued behind it. The ring drains.
//
// Only register-mode polls with a non-zero mask are touched. Memory-mode polls
// (0x80.. header) are left alone entirely.
// — dump what Apple's scheduler actually POLLS for completion.
//
// AMDHWChannel::timestampUpdated -> AMDSWScheduler::timestampUpdated does
// `movl (%rax),%edx`: it polls a MEMORY DWORD at channel+0xc0, the per-channel
// writeback frame, set in AMDHWChannel::init from
// getChannelWriteBackFrameGPUAddr = (*(Hardware+0x518))[0x128]() + idx*0x40.
// Completion is polled memory, NOT an interrupt.
//
// The suspicion this exists to test: our ring's FENCE writes 0x8400000180, and
// 0x180 / 0x40 = 6 -- channel index SIX's slot. If Apple polls chan 14's slot
// instead, it is watching a dword the executed FENCE never touched, which would
// explain a fully drained ring that Apple never notices.
//
// chan+0xc0 is printed both ways because the evidence is ambiguous: the setter is
// named ...GPUAddr, but `movl (%rax)` dereferences directly, which implies a CPU
// pointer. Read-only either way.
// — write the completion value Apple is waiting for, and learn two things.
//
// left one question: the GPU wrote 5 to the FENCE target (read via GART) while
// Apple's polled dword at chan+0xc0 reads 0. Coherency is ruled out -- every
// channel's tailWb lives at its completion slot +0x10 and reads correct live values
// through that same CPU mapping. So either the two are one frame and something else
// is wrong, or they are two different buffers sharing the offset 0x180.
//
// Rather than resolve VA->PA, answer it directly: write through the CPU pointer and
// read back through GART.
//     appears via GART  -> one frame
//     does not appear   -> two distinct buffers, and the FENCE writes somewhere
//                          Apple never polls
//
// The value written is the one the ring's own FENCE carries, derived by walking the
// ring -- not hardcoded, because these addresses shift every boot. So if they ARE
// separate buffers, this hands Apple exactly the completion it never received, and
// whether AMDSWScheduler then proceeds says whether is only this missing write.
//
// Safe to attempt: Apple is already wedged ("further submissions will not be
// accepted") by the time this is useful, and nothing here persists across a reboot.
uint32_t hw_hook_poke_completion() {
    if (!gHardware) { HWLOG("poke-completion: no Hardware pointer"); return 0; }
    char  *hw       = reinterpret_cast<char *>(gHardware);
    void **channels = reinterpret_cast<void **>(hw + kHardwareChannelsOff);

    for (unsigned id = 0; id < kMaxChannels; id++) {
        void *chan = channels[id];
        if (!chan || reinterpret_cast<uintptr_t>(chan) < kKernelHalfBase) continue;
        char *c = reinterpret_cast<char *>(chan);
        if (*reinterpret_cast<uint32_t *>(c + kChannelIdOff) != 14) continue;

        void *ring = *reinterpret_cast<void **>(c + kChannelRingOff);
        if (!ring || reinterpret_cast<uintptr_t>(ring) < kKernelHalfBase) {
            HWLOG("poke-completion: chan id 14 has no ring - REFUSING"); return 0;
        }
        char *r = reinterpret_cast<char *>(ring);
        const uint64_t wptr = *reinterpret_cast<uint64_t *>(r + 0x58);
        void *cpu = *reinterpret_cast<void **>(r + kRingCpuBufOff);
        if (!wptr || !cpu) { HWLOG("poke-completion: ring empty - REFUSING"); return 0; }
        const volatile uint32_t *d = reinterpret_cast<const volatile uint32_t *>(cpu);
        const uint32_t n = (wptr > kRingScanDwords) ? kRingScanDwords : (uint32_t)wptr;

        // Walk for the LAST FENCE: its target is the completion address and its
        // data is the value the scheduler expects.
        uint64_t fenceAddr = 0; uint32_t fenceVal = 0;
        for (uint32_t i = 0; i + 3 < n; i++) {
            if ((d[i] & 0xFF) != 5) continue;
            const uint64_t a = ((uint64_t)d[i + 2] << 32) | d[i + 1];
            if (a < 0x8400000000ULL || a >= 0x8410000000ULL) continue;
            fenceAddr = a; fenceVal = d[i + 3];
        }
        if (!fenceAddr) {
            HWLOG("poke-completion: no FENCE found in the ring - REFUSING"); return 0;
        }

        uint32_t viaGart = 0;
        const bool gartOk = navi48_gart_read_page(fenceAddr, &viaGart, sizeof(viaGart));

        const uint64_t wb = *reinterpret_cast<uint64_t *>(c + 0xc0);
        if (wb < kKernelHalfBase) {
            HWLOG("poke-completion: chan+0xc0 = %#llx is not a kernel pointer - REFUSING",
                  (unsigned long long)wb);
            return 0;
        }
        volatile uint32_t *slot = reinterpret_cast<volatile uint32_t *>(wb);
        const uint32_t before = *slot;

        HWLOG("poke-completion: FENCE @%#llx expects %#x; via GART reads %s%#010x%s; "
              "chan+0xc0 = %#llx reads %#010x",
              (unsigned long long)fenceAddr, fenceVal,
              gartOk ? "" : "<unreadable ", gartOk ? viaGart : 0u, gartOk ? "" : ">",
              (unsigned long long)wb, before);

        // THE TEST: write a probe value through the CPU pointer, read back via GART.
        const uint32_t probe = 0xC0FFEE00u | (fenceVal & 0xFF);
        *slot = probe;
        __asm__ __volatile__("mfence" ::: "memory");

        uint32_t gartAfter = 0;
        const bool ok2 = navi48_gart_read_page(fenceAddr, &gartAfter, sizeof(gartAfter));
        const uint32_t cpuAfter = *slot;

        HWLOG("poke-completion: wrote %#010x via CPU ptr -> CPU reads %#010x, "
              "GART reads %s%#010x%s => %s",
              probe, cpuAfter, ok2 ? "" : "<unreadable ", ok2 ? gartAfter : 0u,
              ok2 ? "" : ">",
              (ok2 && gartAfter == probe) ? "SAME MEMORY (one frame)"
                                          : "DIFFERENT BUFFERS (FENCE writes where Apple never polls)");

        // Now hand Apple the completion it never saw, and let the scheduler run.
        *slot = fenceVal;
        __asm__ __volatile__("mfence" ::: "memory");
        HWLOG("poke-completion: completion dword set to %#x — if AMDSWScheduler was "
              "only waiting on this, it should now advance", fenceVal);
        return 1;
    }
    HWLOG("poke-completion: no chan id 14 found");
    return 0;
}

uint32_t hw_hook_dump_channel_completion() {
    if (!gHardware) { HWLOG("chan-state: no Hardware pointer"); return 0; }
    char  *hw       = reinterpret_cast<char *>(gHardware);
    void **channels = reinterpret_cast<void **>(hw + kHardwareChannelsOff);

    uint32_t shown = 0;
    for (unsigned id = 0; id < kMaxChannels; id++) {
        void *chan = channels[id];
        if (!chan || reinterpret_cast<uintptr_t>(chan) < kKernelHalfBase) continue;
        char *c = reinterpret_cast<char *>(chan);
        const uint32_t chanId = *reinterpret_cast<uint32_t *>(c + kChannelIdOff);
        void *ring = *reinterpret_cast<void **>(c + kChannelRingOff);
        if (!ring) continue;

        const uint64_t wb = *reinterpret_cast<uint64_t *>(c + 0xc0);
        if (wb == 0) {
            HWLOG("chan-state: chan id %u (slot %u): completion word at chan+0xc0 is 0",
                  chanId, id);
            shown++;
            continue;
        }

        if (wb >= kKernelHalfBase) {
            // CPU pointer into the writeback frame.
            const uint32_t v = *reinterpret_cast<volatile uint32_t *>(wb);
            HWLOG("chan-state: chan id %u (slot %u): chan+0xc0 = %#llx (CPU ptr) -> "
                  "completion dword = %#010x", chanId, id,
                  (unsigned long long)wb, v);
        } else {
            // Looks like a GPU/GART address.
            uint32_t v = 0;
            const bool ok = navi48_gart_read_page(wb, &v, sizeof(v));
            HWLOG("chan-state: chan id %u (slot %u): chan+0xc0 = %#llx (GPU addr) -> "
                  "completion dword = %s%#010x%s  [idx*0x40 would put slot %llu here]",
                  chanId, id, (unsigned long long)wb,
                  ok ? "" : "<unreadable ", ok ? v : 0u, ok ? "" : ">",
                  (unsigned long long)((wb & 0xFFFF) / 0x40));
        }
        shown++;
    }
    HWLOG("chan-state: %u channel(s) reported (read-only)", shown);
    return shown;
}

uint32_t hw_hook_neuter_register_polls() {
    if (!gHardware) { HWLOG("poll-neuter: no Hardware pointer"); return 0; }

    uint32_t totalNeutered = 0, ibsTouched = 0, ibsRefused = 0, ringsWalked = 0;
    uint32_t ibsSeen = 0, ibsOverCap = 0, ibsUnreadable = 0, ibsNoPoll = 0;

    // EVERY Apple SDMA ring. Idempotent by construction — a candidate
    // needs mask != 0, and a neutered poll has mask 0, so a second pass finds
    // nothing to do and writes nothing.
    AppleSdmaChan rings[8] {};
    const uint32_t nRings = sdma_enumerate_apple_rings(rings, 8, "poll-neuter");
    if (nRings == 0) { HWLOG("poll-neuter: no Apple SDMA ring - REFUSING"); return 0; }

    for (uint32_t ri = 0; ri < nRings; ri++) {
        void *ring = rings[ri].ring;
        const uint32_t chanId = rings[ri].chanId;
        char *r = reinterpret_cast<char *>(ring);
        const uint64_t wptr = *reinterpret_cast<volatile uint64_t *>(r + 0x58);
        void *cpu = *reinterpret_cast<void *volatile *>(r + kRingCpuBufOff);
        if (!wptr || !cpu || reinterpret_cast<uintptr_t>(cpu) < kKernelHalfBase) {
            HWLOG("poll-neuter: chan %u ring empty or unmapped - skipping", chanId);
            continue;
        }
        ringsWalked++;
        const volatile uint32_t *d = reinterpret_cast<const volatile uint32_t *>(cpu);
        bool ringShort = false;   // Logged by the helper
        const uint32_t n = apple_ring_scan_len(r, wptr, "poll-neuter", chanId, ringShort);

        for (uint32_t i = 0; i + 3 < n; i++) {
            if ((d[i] & 0xFF) != 4) continue;                   // INDIRECT
            const uint64_t ib = ((uint64_t)d[i + 2] << 32) | d[i + 1];
            const uint32_t szDw = d[i + 3];
            if (ib == 0 || szDw == 0) continue;
            ibsSeen++;
            if (szDw > kSdmaIbMaxDwords) {
                ibsOverCap++;
                HWLOG("poll-neuter: chan %u IB %#llx is %u dwords, over the %u-dword IB cap - SKIPPED, polls NOT neutered",
                      chanId, (unsigned long long)ib, szDw, kSdmaIbMaxDwords);
                continue;
            }

            uint32_t *buf = sdma_ib_scratch(kIbSlotNeuter);
            if (!buf) { HWLOG("poll-neuter: IOMalloc of the IB buffer failed - REFUSING"); return 0; }
            const uint32_t bytes = szDw * 4u;
            if (!navi48_gart_read_range(ib, buf, bytes)) {
                ibsUnreadable++;
                HWLOG("poll-neuter: cannot read IB %#llx - skipping",
                      (unsigned long long)ib);
                continue;
            }

            // ---- pass 1: verify the whole IB parses, count candidates ----
            uint32_t candidates = 0;
            bool bad = false;
            for (uint32_t k = 0; k < szDw; ) {
                const uint32_t op = buf[k] & 0xFF;
                const SdmaStride *st = sdma_stride_for(op);
                if (!st) {
                    HWLOG("poll-neuter: chan %u IB %#llx dw %u unknown op %#x (%s) - "
                          "REFUSING THIS IB (nothing written to it)", chanId,
                          (unsigned long long)ib, k, op, sdma_opname(op));
                    bad = true; break;
                }
                if (k + st->dwords > szDw) {
                    HWLOG("poll-neuter: chan %u IB %#llx dw %u runs past the end - "
                          "REFUSING THIS IB", chanId, (unsigned long long)ib, k);
                    bad = true; break;
                }
                if (op == 8 && !sdma_poll_is_memory(buf[k]) && buf[k + 4] != 0)
                    candidates++;
                k += st->dwords;
            }
            if (bad) { ibsRefused++; continue; }
            if (candidates == 0) { ibsNoPoll++; continue; }

            // ---- pass 2: ref=0, mask=0 on those polls only ----
            for (uint32_t k = 0; k < szDw; ) {
                const uint32_t op = buf[k] & 0xFF;
                const SdmaStride *st = sdma_stride_for(op);
                if (op == 8 && !sdma_poll_is_memory(buf[k]) && buf[k + 4] != 0) {
                    HWLOG("poll-neuter: IB %#llx dw %u: REG=%#x ref %#x->0 mask %#x->0",
                          (unsigned long long)ib, k, buf[k + 1] >> 2,
                          buf[k + 3], buf[k + 4]);
                    buf[k + 3] = 0;      // ref
                    buf[k + 4] = 0;      // mask
                }
                k += st->dwords;
            }

            if (!navi48_gart_write_range(ib, buf, bytes)) {
                HWLOG("poll-neuter: write-back to %#llx FAILED - do NOT kick",
                      (unsigned long long)ib);
                return 0;
            }

            // ---- pass 3: read back and confirm ----
            uint32_t *back = sdma_ib_scratch(kIbSlotNeuterBack);
            if (!back) { HWLOG("poll-neuter: IOMalloc of the read-back buffer failed - do NOT kick"); return 0; }
            if (!navi48_gart_read_range(ib, back, bytes)) {
                HWLOG("poll-neuter: read-back of %#llx failed - do NOT kick",
                      (unsigned long long)ib);
                return 0;
            }
            uint32_t stillArmed = 0;
            for (uint32_t k = 0; k < szDw; ) {
                const uint32_t op = back[k] & 0xFF;
                const SdmaStride *st = sdma_stride_for(op);
                if (!st) break;
                if (op == 8 && !sdma_poll_is_memory(back[k]) && back[k + 4] != 0)
                    stillArmed++;
                k += st->dwords;
            }
            HWLOG("poll-neuter: chan %u IB %#llx - %u poll(s) neutered, %u still armed",
                  chanId, (unsigned long long)ib, candidates, stillArmed);
            if (stillArmed) return 0;
            totalNeutered += candidates;
            ibsTouched++;
        }
    }

    HWLOG("poll-neuter: %u Apple SDMA ring(s) walked — %u IB(s) touched, %u refused "
          "(unknown opcode), %u register poll(s) made always-true",
          ringsWalked, ibsTouched, ibsRefused, totalNeutered);
    HWLOG("poll-neuter: IB count check (0.0.212): %u INDIRECT(s) seen = %u touched + %u with no armed poll + %u refused + "
          "%u unreadable + %u over the %u-dword cap -> %s", ibsSeen, ibsTouched, ibsNoPoll, ibsRefused, ibsUnreadable,
          ibsOverCap, kSdmaIbMaxDwords,
          (ibsTouched + ibsNoPoll + ibsRefused + ibsUnreadable + ibsOverCap == ibsSeen) ? "adds up" : "DOES NOT ADD UP");
    return totalNeutered;
}

uint32_t hw_hook_open_cond_exec_gate() {
    if (!gHardware) { HWLOG("open-gate: no Hardware pointer"); return 0; }
    char  *hw       = reinterpret_cast<char *>(gHardware);
    void **channels = reinterpret_cast<void **>(hw + kHardwareChannelsOff);

    for (unsigned id = 0; id < kMaxChannels; id++) {
        void *chan = channels[id];
        if (!chan || reinterpret_cast<uintptr_t>(chan) < kKernelHalfBase) continue;
        char *c = reinterpret_cast<char *>(chan);
        if (*reinterpret_cast<uint32_t *>(c + kChannelIdOff) != 14) continue;
        void *ring = *reinterpret_cast<void **>(c + kChannelRingOff);
        if (!ring || reinterpret_cast<uintptr_t>(ring) < kKernelHalfBase) {
            HWLOG("open-gate: chan id 14 has no ring - REFUSING"); return 0;
        }
        char *r = reinterpret_cast<char *>(ring);
        const uint64_t wptr = *reinterpret_cast<uint64_t *>(r + 0x58);
        void *cpu = *reinterpret_cast<void **>(r + kRingCpuBufOff);
        if (!wptr || !cpu || reinterpret_cast<uintptr_t>(cpu) < kKernelHalfBase) {
            HWLOG("open-gate: ring empty or unmapped - REFUSING"); return 0;
        }
        const volatile uint32_t *d = reinterpret_cast<const volatile uint32_t *>(cpu);
        const uint32_t n = (wptr > kRingScanDwords) ? kRingScanDwords : (uint32_t)wptr;

        for (uint32_t i = 0; i + 4 < n; i++) {
            if ((d[i] & 0xFF) != 9) continue;                 // COND_EXE
            const uint64_t a2  = ((uint64_t)d[i + 2] << 32) | d[i + 1];
            const uint32_t ref = d[i + 3];
            const uint32_t cnt = d[i + 4];
            if (a2 == 0) continue;

            uint32_t cur = 0;
            if (!navi48_gart_read_page(a2, &cur, sizeof(cur))) {
                HWLOG("open-gate: gate @%#llx unreadable - REFUSING",
                      (unsigned long long)a2);
                return 0;
            }
            if (cur == ref) {
                HWLOG("open-gate: gate @%#llx already reads %#010x (== ref) — "
                      "nothing to do", (unsigned long long)a2, cur);
                return 1;
            }
            HWLOG("open-gate: gate @%#llx = %#010x, ref = %#010x, gates %u dwords "
                  "— writing ref so the next kick EXECUTES",
                  (unsigned long long)a2, cur, ref, cnt);

            if (!navi48_gart_write_page(a2, &ref, sizeof(ref))) {
                HWLOG("open-gate: write to %#llx FAILED",
                      (unsigned long long)a2);
                return 0;
            }
            uint32_t back = 0;
            if (!navi48_gart_read_page(a2, &back, sizeof(back)) || back != ref) {
                HWLOG("open-gate: read-back %#010x != ref %#010x — do NOT kick",
                      back, ref);
                return 0;
            }
            HWLOG("open-gate: gate @%#llx now reads %#010x — OPEN",
                  (unsigned long long)a2, back);
            return 1;
        }
        HWLOG("open-gate: chan id 14 has no COND_EXE packet - REFUSING");
        return 0;
    }
    HWLOG("open-gate: no chan id 14 found");
    return 0;
}

uint32_t hw_hook_dump_ring_refs() {
    if (!gHardware) { HWLOG("ring-refs: no Hardware pointer"); return 0; }
    char  *hw       = reinterpret_cast<char *>(gHardware);
    void **channels = reinterpret_cast<void **>(hw + kHardwareChannelsOff);

    uint32_t found = 0;
    for (unsigned id = 0; id < kMaxChannels; id++) {
        void *chan = channels[id];
        if (!chan || reinterpret_cast<uintptr_t>(chan) < kKernelHalfBase) continue;
        char *c = reinterpret_cast<char *>(chan);
        if (*reinterpret_cast<uint32_t *>(c + kChannelIdOff) != 14) continue;
        void *ring = *reinterpret_cast<void **>(c + kChannelRingOff);
        if (!ring || reinterpret_cast<uintptr_t>(ring) < kKernelHalfBase) {
            HWLOG("ring-refs: chan id 14 has no ring"); return 0;
        }
        char *r = reinterpret_cast<char *>(ring);
        const uint64_t wptr = *reinterpret_cast<uint64_t *>(r + 0x58);
        void *cpu = *reinterpret_cast<void **>(r + kRingCpuBufOff);
        if (!wptr || !cpu || reinterpret_cast<uintptr_t>(cpu) < kKernelHalfBase) {
            HWLOG("ring-refs: ring empty or unmapped"); return 0;
        }
        const volatile uint32_t *d = reinterpret_cast<const volatile uint32_t *>(cpu);
        const uint32_t n = (wptr > kRingScanDwords) ? kRingScanDwords : (uint32_t)wptr;

        for (uint32_t i = 0; i + 4 < n; i++) {
            const uint32_t op = d[i] & 0xFF;
            if (op != 9 && op != 5) continue;
            const uint64_t a = ((uint64_t)d[i + 2] << 32) | d[i + 1];
            if (a == 0) continue;
            uint32_t val = 0;
            const bool ok = navi48_gart_read_page(a, &val, sizeof(val));
            if (op == 9) {
                const uint32_t ref = d[i + 3], cnt = d[i + 4];
                HWLOG("ring-refs: [%04x] COND_EXE gate @%#llx = %s%#010x%s "
                      "(ref=%#x, gates %u dwords) -> %s", i,
                      (unsigned long long)a, ok ? "" : "<unreadable ",
                      ok ? val : 0u, ok ? "" : ">", ref, cnt,
                      !ok ? "UNKNOWN" : (val == ref ? "GATE OPEN - the IB runs"
                                                    : "GATE CLOSED - everything skipped"));
            } else {
                HWLOG("ring-refs: [%04x] FENCE target @%#llx = %s%#010x%s "
                      "(expects %#x) -> %s", i,
                      (unsigned long long)a, ok ? "" : "<unreadable ",
                      ok ? val : 0u, ok ? "" : ">", d[i + 3],
                      !ok ? "UNKNOWN" : (val == d[i + 3] ? "FENCE FIRED - stream reached the end"
                                                         : "not fired"));
            }
            found++;
        }
        HWLOG("ring-refs: %u reference(s) read (read-only; nothing written)", found);
        return found;
    }
    HWLOG("ring-refs: no chan id 14 found");
    return 0;
}

uint32_t hw_hook_kick_apple_queue() {
    if (!gHardware) { HWLOG("ext-kick: no Hardware pointer"); return 0; }
    char  *hw       = reinterpret_cast<char *>(gHardware);
    void **channels = reinterpret_cast<void **>(hw + kHardwareChannelsOff);

    for (unsigned id = 0; id < kMaxChannels; id++) {
        void *chan = channels[id];
        if (!chan || reinterpret_cast<uintptr_t>(chan) < kKernelHalfBase) continue;
        char *c = reinterpret_cast<char *>(chan);
        if (*reinterpret_cast<uint32_t *>(c + kChannelIdOff) != 14) continue;
        void *ring = *reinterpret_cast<void **>(c + kChannelRingOff);
        if (!ring || reinterpret_cast<uintptr_t>(ring) < kKernelHalfBase) {
            HWLOG("ext-kick: chan id 14 has no ring - REFUSING"); return 0;
        }
        char *r = reinterpret_cast<char *>(ring);
        const uint64_t wptr   = *reinterpret_cast<uint64_t *>(r + 0x58);
        const uint32_t dwords = *reinterpret_cast<uint32_t *>(r + kRingSizeOff);

        if (wptr == 0) {
            HWLOG("ext-kick: chan id 14 wptr is 0 — Apple has written nothing "
                  "- REFUSING"); return 0;
        }
        if (dwords == 0 || wptr > dwords) {
            HWLOG("ext-kick: wptr %#llx is outside the ring (%u dwords) "
                  "- REFUSING", (unsigned long long)wptr, dwords);
            return 0;
        }

        HWLOG("ext-kick: chan id 14 wptr %#llx dwords (byte %#llx) — ringing "
              "doorbell %#x. THE ENGINE WILL NOW FETCH AND EXECUTE.",
              (unsigned long long)wptr, (unsigned long long)(wptr << 2),
              0x10B << 1);

        const bool ok = navi48_sdma_kick_external_doorbell((uint32_t)wptr,
                                                           0x10B << 1);
        HWLOG("ext-kick: %s", ok ? "doorbell rung" : "FAILED");
        return ok ? 1u : 0u;
    }
    HWLOG("ext-kick: no chan id 14 found");
    return 0;
}

uint32_t hw_hook_program_apple_queue(bool enableRing) {
    if (!gHardware) { HWLOG("ext-queue: no Hardware pointer"); return 0; }
    char  *hw       = reinterpret_cast<char *>(gHardware);
    void **channels = reinterpret_cast<void **>(hw + kHardwareChannelsOff);

    for (unsigned id = 0; id < kMaxChannels; id++) {
        void *chan = channels[id];
        if (!chan || reinterpret_cast<uintptr_t>(chan) < kKernelHalfBase) continue;
        char *c = reinterpret_cast<char *>(chan);
        const uint32_t chanId = *reinterpret_cast<uint32_t *>(c + kChannelIdOff);
        if (chanId != 14) continue;                 // Apple's "14 (SDMA1.1)"
        void *ring = *reinterpret_cast<void **>(c + kChannelRingOff);
        if (!ring || reinterpret_cast<uintptr_t>(ring) < kKernelHalfBase) {
            HWLOG("ext-queue: chan id 14 has no ring"); return 0;
        }
        char *r = reinterpret_cast<char *>(ring);
        const uint64_t ringVa = *reinterpret_cast<uint64_t *>(r + kRingGpuVaOff);
        const uint32_t dwords = *reinterpret_cast<uint32_t *>(r + kRingSizeOff);
        const uint64_t wptr   = *reinterpret_cast<uint64_t *>(r + 0x58);

        HWLOG("ext-queue: chan id 14 ring %p gpuVa %#llx size %u dwords wptr %#llx",
              ring, (unsigned long long)ringVa, dwords, (unsigned long long)wptr);

        if (ringVa == 0 || (ringVa & 0xFF) != 0) {
            HWLOG("ext-queue: ring gpuVa %#llx is 0 or not 256-byte aligned "
                  "(RB_BASE is gpuVa>>8) - REFUSING", (unsigned long long)ringVa);
            return 0;
        }
        if (dwords == 0 || (dwords & (dwords - 1))) {
            HWLOG("ext-queue: ring size %u dwords is 0 or not a power of two "
                  "(RB_SIZE is log2) - REFUSING", dwords);
            return 0;
        }

        // Re-verify residency NOW.: the ring page was NOT mapped before the
        // GART sync ran, and an unmapped ring is exactly what must never be
        // handed to an engine.
        uint64_t pte = 0;
        if (!navi48_gart_read_pte(ringVa & ~0xFFFULL, pte)) {
            HWLOG("ext-queue: cannot read the PTE for ring page %#llx - REFUSING",
                  (unsigned long long)(ringVa & ~0xFFFULL));
            return 0;
        }
        if (!(pte & 1ULL) || !(pte & (1ULL << 63))) {
            HWLOG("ext-queue: ring page %#llx PTE %#llx is NOT RESIDENT "
                  "(needs VALID|IS_PTE) - run `accel synctables` first - REFUSING",
                  (unsigned long long)(ringVa & ~0xFFFULL), (unsigned long long)pte);
            return 0;
        }
        HWLOG("ext-queue: ring page %#llx PTE %#llx phys %#llx RESIDENT",
              (unsigned long long)(ringVa & ~0xFFFULL), (unsigned long long)pte,
              (unsigned long long)(pte & 0xFFFFFFF000ULL));

        // 0x10B is free per; << 1 because doorbell_index is in qword units.
        const uint32_t doorbell = 0x10B << 1;   // 0x216
        const bool ok = navi48_sdma_program_external_queue(ringVa, dwords,
                                                           doorbell, enableRing);
        if (enableRing) {
            HWLOG("ext-queue: program %s — RB_ENABLE=1. The engine WILL fetch from "
                  "this ring. No doorbell is rung here; the engine picks up the "
                  "wptr Apple already wrote.", ok ? "OK" : "FAILED");
        } else {
            HWLOG("ext-queue: program %s — RB_ENABLE=0, no doorbell rung. The engine "
                  "fetches NOTHING until that is deliberately changed.",
                  ok ? "OK" : "FAILED");
        }
        return ok ? 1u : 0u;
    }
    HWLOG("ext-queue: no chan id 14 found");
    return 0;
}

uint32_t hw_hook_start_hw_engines() {
    if (!gHardware) { HWLOG("start-engines: no Hardware pointer"); return 0; }
    void **vt = *reinterpret_cast<void ***>(gHardware);
    if (!vt || reinterpret_cast<uintptr_t>(vt) < kKernelHalfBase) {
        HWLOG("start-engines: bad vtable %p - REFUSING", vt); return 0;
    }
    const uintptr_t a = reinterpret_cast<uintptr_t>(vt[kStartHwEnginesSlot]);
    const uintptr_t b = reinterpret_cast<uintptr_t>(vt[kStopHwEnginesSlot]);
    if (a < kKernelHalfBase || b < kKernelHalfBase ||
        (long)(b - a) != kStartEnginesDelta || (a & 0xFFF) != kStartEnginesPageOff) {
        HWLOG("start-engines: geometry mismatch (delta %#lx expected %#lx, page %#lx "
              "expected %#lx) - REFUSING", (long)(b - a), kStartEnginesDelta,
              (unsigned long)(a & 0xFFF), (unsigned long)kStartEnginesPageOff);
        return 0;
    }

    char *hw = reinterpret_cast<char *>(gHardware);

    // PRE-ARM the register shadow for every SDMA ring before Apple starts them.
    //
    // Apple's SDMAEngine::start() calls ring enable() DIRECTLY, not through our
    // enable_one_ring, so nothing else arms the shadow -- and without it
    // programReadAndWritePointers writes the ring pointer registers (our hook
    // blocks them) and reads them straight back from real hardware, so the
    // readback cannot match and enable() returns false at its second gate.
    // Measured on 0.0.93: startHWEngines succeeded and handed out 9 doorbells,
    // but only 4 rings reached 0xa8=1 for exactly this reason. The 4 that worked
    // are the ones whose registers happened to read back the zeros Apple had just
    // written -- luck, not correctness, the same trap called out.
    //
    // Only rings passing the AMDGFX10SDMARing geometry check are armed, so PM4
    // and every other ring class is left completely alone.
    {
        void **channels = reinterpret_cast<void **>(hw + kHardwareChannelsOff);
        uint32_t armed = 0;
        for (unsigned id = 0; id < kMaxChannels; id++) {
            void *chan = channels[id];
            if (!chan || reinterpret_cast<uintptr_t>(chan) < kKernelHalfBase) continue;
            void *ring = *reinterpret_cast<void **>(reinterpret_cast<char *>(chan) + kChannelRingOff);
            if (!ring || reinterpret_cast<uintptr_t>(ring) < kKernelHalfBase) continue;
            void **rvt = *reinterpret_cast<void ***>(ring);
            if (reinterpret_cast<uintptr_t>(rvt) < kKernelHalfBase) continue;
            const uintptr_t en   = reinterpret_cast<uintptr_t>(rvt[kRingEnableSlot]);
            const uintptr_t gate = reinterpret_cast<uintptr_t>(rvt[kRingGateSlot]);
            if (en < kKernelHalfBase || gate < kKernelHalfBase) continue;
            if ((long)(gate - en) != kRingGateMinusEnable || (en & 0xFFF) != kRingEnablePageOff)
                continue;                                  // not an SDMA ring
            char *r = reinterpret_cast<char *>(ring);
            if (!ensure_regs_hooked(*reinterpret_cast<void **>(r + kRingRegsOff),
                                    "from ring->0x68 (pre-start)"))
                continue;
            shadow_arm(*reinterpret_cast<uint32_t *>(r + kRingRptrLoOff), "rptr lo");
            shadow_arm(*reinterpret_cast<uint32_t *>(r + kRingRptrHiOff), "rptr hi");
            shadow_arm(*reinterpret_cast<uint32_t *>(r + kRingWptrLoOff), "wptr lo");
            shadow_arm(*reinterpret_cast<uint32_t *>(r + kRingWptrHiOff), "wptr hi");
            armed++;
        }
        HWLOG("start-engines: pre-armed the register shadow for %u SDMA ring(s) "
              "(%u register(s) total) so Apple's own enable() can pass its readback",
              armed, gShadowArmed);
    }

    HWLOG("start-engines: calling AMDHardware::startHWEngines (slot %u) on %p; "
          "0x30c=%u 0x30f=%u before", kStartHwEnginesSlot, gHardware,
          *reinterpret_cast<uint8_t *>(hw + kHardwarePowered30cOff),
          *reinterpret_cast<uint8_t *>(hw + kHardwarePowered30fOff));

    typedef uint64_t (*Fn)(void *);
    const uint64_t rv = reinterpret_cast<Fn>(vt[kStartHwEnginesSlot])(gHardware);
    HWLOG("start-engines: startHWEngines returned %llu", (unsigned long long)rv);

    // Report what it actually changed: print the values, judge afterwards.
    void **channels = reinterpret_cast<void **>(hw + kHardwareChannelsOff);
    uint32_t withDoorbell = 0, enabled = 0;
    for (unsigned id = 0; id < kMaxChannels; id++) {
        void *chan = channels[id];
        if (!chan || reinterpret_cast<uintptr_t>(chan) < kKernelHalfBase) continue;
        void *ring = *reinterpret_cast<void **>(reinterpret_cast<char *>(chan) + kChannelRingOff);
        if (!ring || reinterpret_cast<uintptr_t>(ring) < kKernelHalfBase) continue;
        char *r = reinterpret_cast<char *>(ring);
        void *db = *reinterpret_cast<void **>(r + kRingDoorbellOff);
        const uint8_t on = *reinterpret_cast<uint8_t *>(r + kRingEnabledOff);
        if (db) withDoorbell++;
        if (on & 1) enabled++;
        HWLOG("start-engines: chan id %u ring %p doorbell 0xc0=%p enabled 0xa8=%u",
              *reinterpret_cast<uint32_t *>(reinterpret_cast<char *>(chan) + kChannelIdOff),
              ring, db, on);
    }
    HWLOG("start-engines: %u ring(s) now have a doorbell, %u enabled", withDoorbell, enabled);
    return withDoorbell;
}

// AMDHardware::registerChannel(IAMDHWChannel*) — where the enable finally lands
// early enough to matter.
//
// measured the window: all 25 channels register at 9661 ms and the one and
// only submitCommandBuffer arrives at 9694 ms. Enabling on demand at ~43 s is
// ~33 s too late, so the submit has always already bailed on ring->0xa8 == 0.
//
// The original runs FIRST, so the channel is in Hardware->0x408[] before we walk.
// We then re-walk every channel rather than only this one: enable() is idempotent
// and the walk is 32 pointer reads, and it does not depend on the ring already
// being attached at registration time -- which is not verified and not worth
// betting on.
static void   **gRingVt          { nullptr };
static void    *gOrigRingSubmit  { nullptr };
static void    *gOrigRingGetHead { nullptr };
static void    *gOrigRingWriteTail { nullptr };
static uint32_t gRingSubmits     { 0 };
static uint32_t gRingGetHeads    { 0 };
static uint32_t gRingWriteTails  { 0 };

// OBSERVATION ONLY. Each of these calls Apple's original and logs; none
// substitutes our QUEUE1 rptr and none rings a doorbell. That is deliberate:
// routing writeTail to a doorbell kick would leave us one RB_ENABLE=1 away from
// the GPU fetching, and both say install the hooks first and allow the
// kick afterwards, as a separate decision. This step changes Apple's behaviour
// not at all -- it only proves the hooks fire and shows what values it passes.
static uint32_t gRingGetHeadSubs { 0 };

// MILESTONE 3 step 3, Phase B: hook_ringWriteTail below notes every submission so
// the takeover can fire from the event it has always waited for. The definition
// lives at the end of this file with the rest of the boot chain, so it needs a
// forward declaration here.
static void boot_chain_note_submission();

// THE DRAIN. Defined with the boot chain at the end of this file. When it is armed and
// `self` is one of the eight Apple SDMA rings it recorded, it translates the ring range Apple added since the last
// call, calls Apple's original writeTail (which rings the doorbell) under the same lock, stores the result in `rv`
// and returns true. Otherwise it returns false and writeTail behaves exactly as 0.0.268 did.
static bool drain_write_tail(void *self, uint64_t &rv);
// Apple's AMDGFX10SDMARing vtable pointer exactly as chan 14's ring held it before patch_one replaced it: the
// drain hooks the other seven rings only if they carry this SAME vtable (same class, same geometry patch_one checked).
static void **gAppleSdmaRingVt { nullptr };
// sdmamap's two drain-mode switches (set only by the drain's arm, under its lock): no re-ring of Apple's wptr
// (the drain kicks each ring with the wptr it has TRANSLATED), and no in-sdmamap root re-arm (a render-path step
// whose 1500 ms bounded poll must not run while Apple's submitters wait on the drain lock).
static bool gSdmaMapNoRering { false };
static bool gSdmaMapNoRearm  { false };

static uint64_t hook_ringSubmit(void *self) {
    gRingSubmits++;
    if (gRingSubmits <= 8)
        HWLOG("ring-hook: AMDRTRing::submit #%u (ring %p)", gRingSubmits, self);
    if (!gOrigRingSubmit) return 0;
    typedef uint64_t (*Fn)(void *);
    return reinterpret_cast<Fn>(gOrigRingSubmit)(self);
}

//. Apple asks this how far the GPU has consumed its ring, and our own
// register shadow answers 0 forever because it replays the value Apple WROTE. The
// engine has really reached QUEUE1's RB_RPTR, so return that instead.
//
// Domain, MEASURED not inferred: a one-shot sentinel of 0x400 in the shadow
// made Apple's own getHead return 0x100, so getHead shifts the register right by
// ring->0x9c. The value it wants back is therefore DWORDS, not bytes -- returning
// the raw byte value would claim the GPU ran four times past the end of the ring.
//
// This cannot over-report. RB_BASE of the queue we read is 0x84002200, i.e.
// Apple's own ring at 0x8400220000, so the pointer cannot exceed what the engine
// actually reached. If our kick lags Apple's wptr the value is merely conservative
// and Apple waits, which is the safe direction.
static uint64_t hook_ringGetHead(void *self) {
    typedef uint64_t (*Fn)(void *);
    const uint64_t r = gOrigRingGetHead
                     ? reinterpret_cast<Fn>(gOrigRingGetHead)(self) : 0;
    gRingGetHeads++;

    char *rg = reinterpret_cast<char *>(self);
    const uint32_t shift = *reinterpret_cast<uint32_t *>(rg + kRingRptrShiftOff);
    const uint32_t size  = *reinterpret_cast<uint32_t *>(rg + kRingSizeOff);

    uint32_t liveReg = 0, liveWb = 0;
    uint64_t sub = r;
    bool substituted = false;
    if (navi48_sdma_read_external_rptr(&liveReg, &liveWb) && shift < 32 && size) {
        sub         = (uint64_t)((liveReg >> shift) % size);
        substituted = true;
        gRingGetHeadSubs++;
    }

    if (gRingGetHeads <= 8) {
        const uint64_t wptr = *reinterpret_cast<uint64_t *>(rg + 0x58);
        HWLOG("ring-hook: AMDRTRing::getHead #%u: Apple said %llu, we return %llu%s "
              "(ring %p caller %p) | shift=%u size=%u dw wptr=%#llx | "
              "QUEUE1 RPTR=%#x wb=%#x",
              gRingGetHeads, (unsigned long long)r, (unsigned long long)sub,
              substituted ? "" : " [NOT substituted - bridge unavailable]",
              self, __builtin_return_address(0), shift, size,
              (unsigned long long)wptr, liveReg, liveWb);
    }
    return sub;
}

// MILESTONE 3 — the Phase B TRIGGER CURVE. Logging only.
//
// notes/M3-PHASEB-AND-PAIRING.md recommends against Phase B as built, partly on
// the ground that at the first writeTail after the chain completes the ring
// holds ~256 dwords where the working takeover walks 3072. Both halves of that
// rest on a log that stops at EIGHT writeTail lines, so the curve past #8 has
// never been seen. This raises the cap and prints, per call, the two numbers a
// content predicate would actually be built from: the ring wptr, and how many
// INDIRECT packets in the ring point at an IB that xlatregs has NOT translated.
//
// It changes NO behaviour. Phase B remains gated on boot-chain bit 1 exactly as
// before; boot_chain_note_submission() below is called identically.
//
// It never DEREFERENCES an IB address. A torn read across a 4-dword INDIRECT
// packet while Apple appends yields a bogus address, and the hazard the review
// names is writing through such an address — so this compares against
// gXlatDone and stops there. The scan is capped so a 64 Ki-dword ring can never
// turn one submission into an unbounded walk on Apple's own thread.
static constexpr uint32_t kWriteTailLogCap  = 64;
static constexpr uint32_t kWriteTailScanCap = 16384;   // dwords

static void ring_count_untranslated(char *r, uint64_t wptr, uint32_t &ibs,
                                    uint32_t &untranslated, bool &shortScan) {
    ibs = 0; untranslated = 0; shortScan = false;
    void *cpu = *reinterpret_cast<void *volatile *>(r + kRingCpuBufOff);
    if (!wptr || !cpu || reinterpret_cast<uintptr_t>(cpu) < kKernelHalfBase) return;
    const uint32_t size = *reinterpret_cast<const uint32_t *>(r + kRingSizeOff);
    uint64_t n = wptr;
    if (size && n > size) n = size;
    if (n > kWriteTailScanCap) { n = kWriteTailScanCap; shortScan = true; }
    const volatile uint32_t *d = reinterpret_cast<const volatile uint32_t *>(cpu);
    const uint32_t lim = (uint32_t)n;
    for (uint32_t i = 0; i + 3 < lim; i++) {
        if ((d[i] & 0xFF) != 4) continue;                       // INDIRECT
        const uint64_t ib = ((uint64_t)d[i + 2] << 32) | d[i + 1];
        if (ib == 0 || d[i + 3] == 0) continue;
        ibs++;
        if (!xlat_seen(ib)) untranslated++;
    }
}

static uint64_t hook_ringWriteTail(void *self) {
    gRingWriteTails++;
    // (SKIP82.md item 4, the unknown-write rule) an Apple SDMA ring submission (every ring drain_write_tail
    // takes routes here) writes destinations switch 82 does not enumerate: every entry. BEFORE Apple's original rings the doorbell.
    if (gN48Sk82Live) navi48_sk82_ev(N48_SK82_EV_SDMA, 0u, 0u);
    if (gN48D84Live) navi48_d84_unknown();   // build 0.0.529 fix pass MF-1/S3: an Apple SDMA submission (ON: every key; SHADOW: counted)
    {
        uint64_t drv = 0;
        if (drain_write_tail(self, drv)) return drv;   // Translated, then Apple's original rang
    }
    if (gRingWriteTails <= kWriteTailLogCap) {
        char *r = reinterpret_cast<char *>(self);
        const uint64_t wptr = *reinterpret_cast<uint64_t *>(r + 0x58);
        uint32_t ibs = 0, untx = 0;
        bool shortScan = false;
        ring_count_untranslated(r, wptr, ibs, untx, shortScan);
        HWLOG("ring-hook: AMDRTRing::writeTail #%u wptr 0x58=0x%llx (%llu dw) 0x54=0x%x "
              "| INDIRECT %u seen, %u NOT yet translated%s "
              "(ring %p) [no doorbell kick — observation only]",
              gRingWriteTails, (unsigned long long)wptr, (unsigned long long)wptr,
              *reinterpret_cast<uint32_t *>(r + 0x54), ibs, untx,
              shortScan ? " [SHORT scan - entries beyond the cap NOT seen]" : "", self);
    }
    // MILESTONE 3 step 3, Phase B: a submission is the event the
    // takeover has always waited for — the scripted sequence runs it ~3 s after
    // the client's `committed` precisely because the frames it rewrites do not
    // exist until then (rule 19, rule 62). This only notes the event and latches;
    // the work happens on its own thread so Apple's submitting thread is never
    // held while we walk its rings. Inert unless boot-chain bit 1 is set AND
    // Phase A has completed.
    boot_chain_note_submission();
    if (!gOrigRingWriteTail) return 0;
    typedef uint64_t (*Fn)(void *);
    return reinterpret_cast<Fn>(gOrigRingWriteTail)(self);
}

// Install the three ring hooks on Apple's chan id 14 ring. Inert by design.
// — invoke the reader Apple never invokes.
//
// got the GPU's FENCE to write the completion dword at chan+0xc0, and
// showed that is INERT: AMDSWScheduler::timestampUpdated does `movl (%rax),%edx`
// through a pointer it is handed, so a correct value sits unread until someone
// calls it. Our kext owns the interrupt controller, so the five TRAPs land on our
// IH and `timeStampInterruptCallback` never runs.
//
// AMDRadeonX6000_AMDHWChannel::timestampUpdated @0xbe08502 is that invoker. Its
// signature is confirmed by two independent sources: the disassembly reads only
// %rdi, and the symbol's mangled suffix is `Ev` = (void). It reads chan+0xc0
// itself and tail-calls the scheduler, so one call with the channel is the whole
// bridge -- no argument has to be synthesised.
//
// The address is derived from a slide taken off a pointer we already captured
// (AMDRTRing::getHead, static VA known), and BOTH ends are geometry-checked the
// way patch_one checks a vtable before trusting it: the slide source must carry
// getHead's page offset, the slide must be page-aligned, and the computed target
// must carry timestampUpdated's page offset. Any mismatch refuses rather than
// calling into an unverified kernel address.
static constexpr uintptr_t kVaRingGetHead      = 0x0be1bc5cULL;
static constexpr uintptr_t kVaChanTimestampUpd = 0x0be08502ULL;

// — register chan 14 with the scheduler so timestampUpdated takes PATH A.
//
// measured the bridge firing path B: chan+0xe0 is -1, so the channel caches the
// completion stamp at 0x84 and tail-calls vtbl[0x230] instead of reaching
// AMDSWScheduler::timestampUpdated and its retire loop.
//
// AMDHWChannel::init sets 0xe0 only after a successful registration:
//     sched = chan->0x20->vtbl[0x3b0]()
//     if (AMDSWScheduler::addHWChannel(sched, chan, chan->0x0c)) chan->0xe0 = id;
// Three predicates gate it in init and at least one was false for chan 14.
//
// Replaying it post-hoc is safe because addHWChannel guards itself: NULL channel,
// id >= 32, and slot-already-occupied each return 0 having written nothing. We only
// write chan+0xe0 when it returns success, exactly as init does. Setting 0xe0
// WITHOUT the registration would be the dangerous move -- the retire loop stores
// through pointers taken from a slot that was never initialised.
static constexpr uintptr_t kVaAddHWChannel  = 0x0be171d6ULL;
static constexpr unsigned  kIfaceSchedSlot  = 944 / 8;    // vtbl[0x3b0]
static constexpr uintptr_t kChanIfaceOff    = 0x20;
static constexpr uintptr_t kChanQueueIdxOff = 0xe0;

// — read the scheduler's HW-channel slot instead of theorising about it.
//
// checkTimestamps() walks sched+0x58 and, per slot: if produced != completed it
// calls the channel's timestampUpdated to retire; if they are EQUAL it marks the
// slot ready at +0x71. advance() then calls advance(HwChannelCtx&) for the ready
// slots, which submits and raises produced. The cycle is self-priming, so the
// question is which of those numbers is not what the cycle expects.
//
// The slot is located with Apple's own accessor rather than our arithmetic:
//     AMDSWScheduler::getTimestampStat(unsigned long id) const  @0xbe1878a
//         cmpq $31,%rsi ; ja -> 0            bounds-checked
//         sched+0x58 + id*152 + 0x88         the returned pointer
//         slot+0x08 (channel) NULL -> returns NULL
// so a NULL return is itself the answer to "is chan 14 registered at all?".
// Read-only: this calls one const accessor and dereferences nothing it did not
// hand back.
static constexpr uintptr_t kVaGetTimestampStat = 0x0be1878aULL;
static constexpr uintptr_t kSlotStatOff        = 0x88;

// — dump the stamp array the Metal client actually waits on.
//
// decoded AMDAccelEventMachine::waitForStamp: it resolves against
// accel+0x1f30 + index*64, returns at once when the current value already meets the
// target, and bounds the index against accel+0x1e78. measured the scheduler
// completing (produced == completed == 5 on BOTH tables) while blit2 stayed
// Scheduled, so this array is the next thing that either moves or does not.
//
// Apple instantiates a per-ASIC SUBCLASS of AMDGraphicsAccelerator, so an exact
// class-name match finds nothing -- metaCast is required (the same lesson
// Navi48AccelPeer records at its own lookup). Read-only throughout.
static constexpr uintptr_t kAccelStampArrayOff = 0x1f30;   // 7984
static constexpr uintptr_t kAccelStampBoundOff = 0x1e78;   // 7800
static constexpr uintptr_t kStampStride        = 64;       // getStampOffset: idx << 6

// — write the stamp the Metal client is actually waiting on.
//
// measured every stamp at accel+0x1f30 reading ZERO through a kick that fired
// its FENCE, while the scheduler beneath completed fully. found why:
// AMDHWHandler::signalChannelStamp is the sole writer, it lives at AMDHWHandler
// vtable slot 0x230, and AMDHWChannel::timestampUpdated reaches it ONLY on path B
// (chan+0xe0 == -1). This machine has chan+0xe0 == 14, so it takes path A, which
// retires the scheduler and never writes a stamp.
//
// Rather than flip chan+0xe0 -- which indexes the scheduler table whose slot the
// retire loop stores through -- call the writer directly with the object path
// B would have used: chan+0x38, chan+0x0c as the index, and the completion dword at
// chan+0xc0 as the value.
//
// The hypothesis that chan+0x38 is an AMDHWHandler is NOT established statically:
// AMDHardware vtbl[0x2c8] resolves to an unexported local. So this verifies it at
// RUNTIME by vtable identity against __ZTV27AMDRadeonX6000_AMDHWHandler and refuses
// on mismatch -- a wrong guess then costs a log line, not a panic.
static constexpr uintptr_t kVaHWHandlerVtable = 0x0bf2c698ULL;  // __ZTV27..AMDHWHandler
static constexpr uintptr_t kHandlerStampSlot  = 0x230 / 8;      // signalChannelStamp
static constexpr uintptr_t kChanHandlerOff    = 0x38;

uint32_t hw_hook_signal_stamp() {
    if (!gHardware)        { HWLOG("signal-stamp: no Hardware pointer"); return 0; }
    if (!gOrigRingGetHead) { HWLOG("signal-stamp: ring hooks not installed - no slide"); return 0; }
    const uintptr_t gh = reinterpret_cast<uintptr_t>(gOrigRingGetHead);
    if ((gh & 0xFFFULL) != (kVaRingGetHead & 0xFFFULL)) {
        HWLOG("signal-stamp: slide source page offset wrong - REFUSING"); return 0;
    }
    const uintptr_t slide = gh - kVaRingGetHead;
    if (slide & 0xFFFULL) { HWLOG("signal-stamp: slide not page aligned - REFUSING"); return 0; }

    char  *hw       = reinterpret_cast<char *>(gHardware);
    void **channels = reinterpret_cast<void **>(hw + kHardwareChannelsOff);
    for (unsigned id = 0; id < kMaxChannels; id++) {
        void *chan = channels[id];
        if (!chan || reinterpret_cast<uintptr_t>(chan) < kKernelHalfBase) continue;
        char *c = reinterpret_cast<char *>(chan);
        const uint32_t chanId = *reinterpret_cast<uint32_t *>(c + kChannelIdOff);
        if (chanId != 14) continue;

        void *obj = *reinterpret_cast<void **>(c + kChanHandlerOff);
        if (!obj || reinterpret_cast<uintptr_t>(obj) < kKernelHalfBase) {
            HWLOG("signal-stamp: chan+0x38 is not a kernel pointer (%p) - REFUSING", obj);
            return 0;
        }
        void **objVt = *reinterpret_cast<void ***>(obj);
        // An object's vtable pointer points at the __ZTV symbol PLUS the two header
        // words, which is why the expected value carries +16.
        const uintptr_t expect = kVaHWHandlerVtable + slide + 16;
        HWLOG("signal-stamp: chan 14 chan+0x38=%p vtable=%p expected AMDHWHandler=%p "
              "(slide %#llx)", obj, objVt, (void *)expect, (unsigned long long)slide);
        if (reinterpret_cast<uintptr_t>(objVt) != expect) {
            HWLOG("signal-stamp: chan+0x38 is NOT an AMDHWHandler - the "
                  "hypothesis is WRONG. Nothing called, nothing written.");
            return 0;
        }

        const uint64_t wbPtr = *reinterpret_cast<uint64_t *>(c + 0xc0);
        if (wbPtr < kKernelHalfBase) {
            HWLOG("signal-stamp: chan+0xc0 unusable - REFUSING"); return 0;
        }
        const uint32_t value = *reinterpret_cast<volatile uint32_t *>(wbPtr);
        void *fn = objVt[kHandlerStampSlot];
        if (!fn || reinterpret_cast<uintptr_t>(fn) < kKernelHalfBase) {
            HWLOG("signal-stamp: vtable slot 0x230 is not a kernel address - REFUSING");
            return 0;
        }
        HWLOG("signal-stamp: calling signalChannelStamp(%p, id=%u, value=%u) at %p",
              obj, chanId, value, fn);
        typedef void (*StampFn)(void *, int, unsigned int);
        reinterpret_cast<StampFn>(fn)(obj, (int)chanId, value);
        HWLOG("signal-stamp: RETURNED - run `accel stampstate` to see if the array moved");
        return 1;
    }
    HWLOG("signal-stamp: no chan id 14 found");
    return 0;
}

uint32_t hw_hook_stamp_state() {
    IOService *accel = nullptr;
    if (IORegistryIterator *ri = IORegistryIterator::iterateOver(
            gIOServicePlane, kIORegistryIterateRecursively)) {
        while (IORegistryEntry *e = ri->getNextObject()) {
            if (e->metaCast("AMDRadeonX6000_AMDGraphicsAccelerator")) {
                accel = OSDynamicCast(IOService, e);
                if (accel) break;
            }
        }
        ri->release();
    }
    if (!accel) { HWLOG("stamp-state: no AMDGraphicsAccelerator subclass found"); return 0; }

    char *a = reinterpret_cast<char *>(accel);
    const uint32_t bound = *reinterpret_cast<uint32_t *>(a + kAccelStampBoundOff);
    char *arr = *reinterpret_cast<char **>(a + kAccelStampArrayOff);
    HWLOG("stamp-state: accel=%p class=%s  stampArray(+0x1f30)=%p bound(+0x1e78)=%u",
          accel, accel->getMetaClass()->getClassName(), arr, bound);
    if (!arr || reinterpret_cast<uintptr_t>(arr) < kKernelHalfBase) {
        HWLOG("stamp-state: stamp array is not a kernel pointer - REFUSING to read");
        return 0;
    }
    if (bound == 0 || bound > 256) {
        HWLOG("stamp-state: implausible bound %u - REFUSING", bound);
        return 0;
    }
    uint32_t shown = 0;
    for (uint32_t i = 0; i < bound && shown < 24; i++) {
        const uint32_t v = *reinterpret_cast<volatile uint32_t *>(arr + (uint64_t)i * kStampStride);
        if (v == 0) continue;                       // never used
        HWLOG("stamp-state: stamp[%2u] @ +%#06llx = %u", i,
              (unsigned long long)((uint64_t)i * kStampStride), v);
        shown++;
    }
    if (!shown) HWLOG("stamp-state: every stamp in 0..%u reads ZERO - nothing has "
                      "advanced this array", bound - 1);
    return 1;
}

//: measure the gap between Apple's stamp TARGET and the HARDWARE stamp.
// Strictly read-only. Geometry:
//   accel + 0x1a78 + idx*8 -> AMDAccelChannel
//   chan  + 0x20           -> the stamp index      chan + 0x1b0 -> &stampArray[idx]
//   chan  + 0x18 -> +0x380 -> the event machine
//   em    + idx*24 + 0xfc  -> TARGET   +0xf8 cached HW   +0x104 submitted
//   em    + 0x20/0x28/0x30 -> base / pointer array / count
// — invoke AMDSWScheduler::checkTimestamps() once.
// measured that this function has seven callers and every one is a WAIT path;
// blit2's AMDUserQueue::waitForCompletion is not among them. So with the completion
// dword written and chan+0x84 still 0, the retire pass simply never runs. This calls
// Apple's own retire entry point - it fabricates nothing.
// — invoke AMDSWScheduler::advance() once: Apple's own retry entry point,
// exactly what AMDSWScheduler::timerCallback tail-calls. It walks slots
// 0..maxId and services every slot whose ready byte is set. measured SWQ 26
// blocked on a dependency that is now MET with its cursor never advanced, and
// advance()'s dependency bail sets that context's ready byte - so if the retry
// simply never runs, this releases it. Fabricates nothing.
// — un-pause the SW scheduler by calling Apple's own resume().
//
// One blit pauses the scheduler permanently: eventTimeout -> resetHardwareAndReplay
// -> pause() at +0x7f (sched+0x70 = 1), then resetHardware() FAILS and sets its own
// give-up latch (hw+0x205e4, measured 0 -> 0x4000 across a single blit,), and
// the failure exit at 0xbdc89c6 returns before EITHER resume() call site (+0x19b and
// +0x28d,). Nothing in Apple's code ever clears the flag again.
//
// While it is set, advance() clears each ready byte and immediately restores it,
// dispatching nothing (measured: SWQ 26's cursor stayed at 0 with its
// dependency MET). So this is the one lever between a fully satisfied accounting
// layer and a Metal client that never wakes.
//
// Apple's resume() is called, NOT a byte poke. measured its store as
// `mov byte [rbx+0x70], 0`, but the function is 60 bytes -- whatever else it does is
// exactly what a poke would omit.
//
// Deliberately does NOT call advance() afterwards: keeping the two separate means a
// failure localises to one of them. The flag is printed before and after so a no-op
// is visible rather than inferred.
uint32_t hw_hook_resume_scheduler() {
    if (!gHardware)        { HWLOG("resume: no Hardware pointer"); return 0; }
    if (!gOrigRingGetHead) { HWLOG("resume: ring hooks not installed - no slide"); return 0; }
    const uintptr_t gh = reinterpret_cast<uintptr_t>(gOrigRingGetHead);
    if ((gh & 0xFFFULL) != (kVaRingGetHead & 0xFFFULL)) {
        HWLOG("resume: slide source page offset wrong - REFUSING"); return 0;
    }
    const uintptr_t slide = gh - kVaRingGetHead;
    if (slide & 0xFFFULL) { HWLOG("resume: slide not page aligned - REFUSING"); return 0; }

    static constexpr uintptr_t kVaResume = 0x0be184aaULL;   // AMDSWScheduler::resume()
    const uintptr_t fn = kVaResume + slide;
    if (fn < kKernelHalfBase || (fn & 0xFFFULL) != (kVaResume & 0xFFFULL)) {
        HWLOG("resume: computed resume() %p fails geometry - REFUSING", (void *)fn); return 0;
    }

    char  *hw       = reinterpret_cast<char *>(gHardware);
    void **channels = reinterpret_cast<void **>(hw + kHardwareChannelsOff);
    for (unsigned id = 0; id < kMaxChannels; id++) {
        void *chan = channels[id];
        if (!chan || reinterpret_cast<uintptr_t>(chan) < kKernelHalfBase) continue;
        char *c = reinterpret_cast<char *>(chan);
        if (*reinterpret_cast<uint32_t *>(c + kChannelIdOff) != 14) continue;

        void *iface = *reinterpret_cast<void **>(c + kChanIfaceOff);
        if (!iface || reinterpret_cast<uintptr_t>(iface) < kKernelHalfBase) {
            HWLOG("resume: iface not a kernel pointer - REFUSING"); return 0;
        }
        void **ivt = *reinterpret_cast<void ***>(iface);
        if (!ivt || reinterpret_cast<uintptr_t>(ivt) < kKernelHalfBase) {
            HWLOG("resume: iface has no vtable - REFUSING"); return 0;
        }
        typedef void *(*GetSchedFn)(void *);
        void *getSched = ivt[kIfaceSchedSlot];
        if (reinterpret_cast<uintptr_t>(getSched) < kKernelHalfBase) {
            HWLOG("resume: iface vtbl[0x3b0] not a kernel address - REFUSING"); return 0;
        }
        void *sched = reinterpret_cast<GetSchedFn>(getSched)(iface);
        if (!sched || reinterpret_cast<uintptr_t>(sched) < kKernelHalfBase) {
            HWLOG("resume: scheduler %p unusable - REFUSING", sched); return 0;
        }

        volatile uint8_t *flag = reinterpret_cast<volatile uint8_t *>(
            reinterpret_cast<char *>(sched) + 0x70);
        const uint8_t before = *flag;
        HWLOG("resume: sched=%p  sched+0x70 BEFORE = %u (%s); calling resume() at %p "
              "(slide %p)", sched, before,
              (before & 1) ? "PAUSED" : "already running", (void *)fn, (void *)slide);

        typedef void (*ResumeFn)(void *);
        reinterpret_cast<ResumeFn>(fn)(sched);

        const uint8_t after = *flag;
        HWLOG("resume: sched+0x70 AFTER = %u -> %s", after,
              (after & 1) ? "*** STILL PAUSED - resume() did not clear it ***"
                          : "RUNNING - the scheduler is un-paused");
        return (after & 1) ? 0u : 1u;
    }
    HWLOG("resume: no chan id 14 found");
    return 0;
}

// 283: the surgical fix for the 09:47 panic. established the chain:
// hw+0x20548 bit 6 is CLEAR -> powerUpHW bails -> AMDHardware::powerUp never runs
// -> powerUpHWEngines never walks 0x3b0[0..10] -> GFX10PM4Engine::powerUp never
// runs -> doStart never stores engine+0x340 -> verifyThreadsActive calls
// preempt(NULL) -> panic.
//
// Rather than force the gate (which would run powerUp's other six slots, and
// whose descendants dereference hw+0x20838 - NULL because OUR setVMRegisters
// no-op is its only writer; that is the real cause of the 0.0.74 CR2=0 panic),
// call the one thing that fills the field: GFX10PM4Engine::powerUp, which is a
// 14-byte thunk tail-calling vtbl[0x148] -> doStart(false).
//
// The guard is an EXACT address match: the slot must resolve to 0xbe24038 after
// removing the slide, so this can only ever land on that function.
//: initComputeMQD(4) fails its second gate because AMDHWMemory+0x98
// bit 0 is clear. The ONLY writer is setVirtualSpace(IOMemoryDescriptor*)
// @0xbe0ec26, which sets +0xa8 = md AND +0x98 = 1 TOGETHER - which is exactly why
// the bit must never be poked directly (mapOffset dereferences +0xa8).
//
// setVirtualSpace has no direct callers in ANY generation (X4000/X5000/X6000), so
// no shipping driver can show us the intended descriptor; we supply one and justify
// its shape from the consumer contract, with that contract VERIFIED, not assumed.
uint32_t hw_hook_set_virtual_space() {
    n48dcn::FmAdmission admission;
    if (!admission) return 0;
    if (!gHardware)        { HWLOG("setvspace: no Hardware pointer"); return 0; }
    if (!gOrigRingGetHead) { HWLOG("setvspace: ring hooks not installed - no slide"); return 0; }
    const uintptr_t gh = reinterpret_cast<uintptr_t>(gOrigRingGetHead);
    if ((gh & 0xFFFULL) != (kVaRingGetHead & 0xFFFULL)) {
        HWLOG("setvspace: slide source page offset wrong - REFUSING"); return 0;
    }
    const uintptr_t slide = gh - kVaRingGetHead;
    if (slide & 0xFFFULL) { HWLOG("setvspace: slide not page aligned - REFUSING"); return 0; }

    static constexpr uintptr_t kVaSetVirtualSpace   = 0x0be0ec26ULL;
    static constexpr unsigned  kSetVirtualSpaceSlot = 37;   // byte 0x128, measured

    char *hw   = reinterpret_cast<char *>(gHardware);
    void *mem  = *reinterpret_cast<void **>(hw + kHardwareMemMgrOff);
    if (!mem || reinterpret_cast<uintptr_t>(mem) < kKernelHalfBase) {
        HWLOG("setvspace: hw+0x370 is not a memory manager (%p) - REFUSING", mem); return 0;
    }
    void **mvt = *reinterpret_cast<void ***>(mem);
    if (!mvt || reinterpret_cast<uintptr_t>(mvt) < kKernelHalfBase) {
        HWLOG("setvspace: memory manager has no vtable - REFUSING"); return 0;
    }
    void *fn = mvt[kSetVirtualSpaceSlot];
    const uintptr_t st = reinterpret_cast<uintptr_t>(fn) - slide;
    if (st != kVaSetVirtualSpace) {
        HWLOG("setvspace: slot %u resolves to 0x%llx, not setVirtualSpace (0x%llx) - REFUSING",
              kSetVirtualSpaceSlot, (unsigned long long)st,
              (unsigned long long)kVaSetVirtualSpace);
        return 0;
    }

    volatile uint8_t *f98 = reinterpret_cast<volatile uint8_t *>(
        reinterpret_cast<char *>(mem) + 0x98);
    const uint8_t before98 = *f98;
    if (before98 & 1) {
        // An already published descriptor is just as unrevocable as a new one.
        navi48_note_external_vram_mapping();
        HWLOG("setvspace: mem+0x98 already set - nothing to do"); return 1;
    }

    uint64_t phys = 0, size = 0;
    if (!navi48_bar0_aperture(phys, size) || !phys || !size) {
        HWLOG("setvspace: BAR0 aperture unknown - REFUSING"); return 0;
    }
    IOMemoryDescriptor *md = IOMemoryDescriptor::withPhysicalAddress(
        (IOPhysicalAddress)phys, (IOByteCount)size, kIODirectionInOut);
    if (!md) {
        HWLOG("setvspace: withPhysicalAddress(%#llx, %#llx) failed",
              (unsigned long long)phys, (unsigned long long)size); return 0;
    }
    // Conservative even if the later contract check refuses: record before
    // Apple's memory manager can retain or map the entire writable BAR.
    navi48_note_external_vram_mapping();

    // POSITIVE CONTROL. mapOffset bounds offset+length against
    // descriptor->vtbl[0x1c8](). That looks like a length, but the SAME byte offset
    // is !vtbl[0x140]() on the channel classes, so verify it against a
    // value we already know before installing anything into Apple's manager.
    const IOByteCount realLen = md->getLength();
    void **dvt = *reinterpret_cast<void ***>(md);
    bool contractOk = false;
    if (dvt && reinterpret_cast<uintptr_t>(dvt) >= kKernelHalfBase) {
        void *lenFn = dvt[0x1c8 / 8];
        if (reinterpret_cast<uintptr_t>(lenFn) >= kKernelHalfBase) {
            typedef uint64_t (*LenFn)(void *);
            const uint64_t viaSlot = reinterpret_cast<LenFn>(lenFn)(md);
            contractOk = (viaSlot == (uint64_t)realLen);
            HWLOG("setvspace: contract check - getLength()=0x%llx vtbl[0x1c8]()=0x%llx -> %s",
                  (unsigned long long)realLen, (unsigned long long)viaSlot,
                  contractOk ? "MATCH - 0x1c8 IS the length accessor"
                             : "*** MISMATCH - 0x1c8 is NOT getLength - REFUSING ***");
        } else {
            HWLOG("setvspace: descriptor vtbl[0x1c8] not a kernel address - REFUSING");
        }
    }
    if (!contractOk) { md->release(); return 0; }

    HWLOG("setvspace: installing descriptor %p (phys %#llx, %llu MiB) through slot %u",
          md, (unsigned long long)phys, (unsigned long long)(size >> 20),
          kSetVirtualSpaceSlot);
    typedef void (*SetVSFn)(void *, void *);
    reinterpret_cast<SetVSFn>(fn)(mem, md);

    const uint8_t after98 = *f98;
    HWLOG("setvspace: mem+0x98 %u -> %u ; mem+0xa8 = 0x%llx ; mem+0xb0 = 0x%llx -> %s",
          before98, after98,
          (unsigned long long)*reinterpret_cast<volatile uint64_t *>(
              reinterpret_cast<char *>(mem) + 0xa8),
          (unsigned long long)*reinterpret_cast<volatile uint64_t *>(
              reinterpret_cast<char *>(mem) + 0xb0),
          (after98 & 1) ? "*** INSTALLED - gate 2 should now pass ***"
                        : "still clear - setVirtualSpace refused it");
    // Apple stores md at mem+0xa8 and never releases it (teardown releases only
    // +0xb0, the map). So we must NOT release it either: a deliberately retained
    // reference. An instrument, not a fix.
    return (after98 & 1) ? 1u : 0u;
}

//: enable the KIQ ring. MEASURED, not assumed:
//   live vtable 0xbf33348 = "vtable for AMDGFX10ComputeRing + 0x10" -> the KIQ ring
//   IS a GFX10ComputeRing (AMDCommandRing is a base further down, which is why
//   getRingBlock/commitBlock also work on it).
//   slot 0x130 = 0xbe1d120 = GFX10ComputeRing::enable()
//   slot 0x140 = mov al,[rdi+0xa8] ; and al,1 ; ret  -> the exact predicate
//                submitKIQFrame gates on ("KIQ ring is disabled",)
// enable() is 70 bytes, has no divq and no virtual calls, and dereferences ONLY
// +0xb0 (rptr wb) and +0xc8 (tail wb) - never +0xc0 - so's NULL-doorbell
// panic cannot fire inside it. But writeTail DOES dereference +0xc0 on the first
// submit, so refuse unless the doorbell is already set, which only a prior
// doStart/startKIQ provides.
// enable_one_ring is deliberately NOT reused: its class guard correctly rejects
// this ring as "not an AMDGFX10SDMARing", and calling slot 38 blind across class
// families is exactly what that guard exists to prevent.
uint32_t hw_hook_kiq_enable() {
    if (!gHardware)        { HWLOG("kiq-enable: no Hardware pointer"); return 0; }
    if (!gOrigRingGetHead) { HWLOG("kiq-enable: ring hooks not installed - no slide"); return 0; }
    const uintptr_t gh = reinterpret_cast<uintptr_t>(gOrigRingGetHead);
    if ((gh & 0xFFFULL) != (kVaRingGetHead & 0xFFFULL)) {
        HWLOG("kiq-enable: slide source page offset wrong - REFUSING"); return 0;
    }
    const uintptr_t slide = gh - kVaRingGetHead;
    if (slide & 0xFFFULL) { HWLOG("kiq-enable: slide not page aligned - REFUSING"); return 0; }

    static constexpr uintptr_t kVaComputeRingEnable = 0x0be1d120ULL;

    char  *hw   = reinterpret_cast<char *>(gHardware);
    void **engs = reinterpret_cast<void **>(hw + kHardwareEnginesOff);
    for (unsigned e = 0; e < kHardwareEngineSlots; e++) {
        void *eng = engs[e];
        if (!eng || reinterpret_cast<uintptr_t>(eng) < kKernelHalfBase) continue;
        char *pe = reinterpret_cast<char *>(eng);
        if (*reinterpret_cast<volatile uint32_t *>(pe + 0x348) != 5) continue;   // the PM4 engine

        void *kiq = *reinterpret_cast<void **>(pe + 0xe0);
        if (!kiq || reinterpret_cast<uintptr_t>(kiq) < kKernelHalfBase) {
            HWLOG("kiq-enable: engine+0xe0 is %p - REFUSING", kiq); return 0;
        }
        void *ring = *reinterpret_cast<void **>(reinterpret_cast<char *>(kiq) + 0x30);
        if (!ring || reinterpret_cast<uintptr_t>(ring) < kKernelHalfBase) {
            HWLOG("kiq-enable: KIQ chan+0x30 is %p - REFUSING", ring); return 0;
        }
        void **rvt = *reinterpret_cast<void ***>(ring);
        if (!rvt || reinterpret_cast<uintptr_t>(rvt) < kKernelHalfBase) {
            HWLOG("kiq-enable: KIQ ring has no vtable - REFUSING"); return 0;
        }
        void *fn = rvt[0x130 / 8];
        const uintptr_t st = reinterpret_cast<uintptr_t>(fn) - slide;
        if (st != kVaComputeRingEnable) {
            HWLOG("kiq-enable: slot 0x130 is 0x%llx, not GFX10ComputeRing::enable (0x%llx)"
                  " - REFUSING", (unsigned long long)st,
                  (unsigned long long)kVaComputeRingEnable);
            return 0;
        }

        char *r = reinterpret_cast<char *>(ring);
        void *rptrWb  = *reinterpret_cast<void **>(r + 0xb0);
        void *tailWb  = *reinterpret_cast<void **>(r + kRingTailWbOff);
        void *doorbell= *reinterpret_cast<void **>(r + kRingDoorbellOff);
        const uint8_t before = *reinterpret_cast<volatile uint8_t *>(r + kRingEnabledOff);
        HWLOG("kiq-enable: ring=%p enabled=%u rptrWb(0xb0)=%p tailWb(0xc8)=%p doorbell(0xc0)=%p",
              ring, before, rptrWb, tailWb, doorbell);
        if (before & 1) { HWLOG("kiq-enable: already enabled - nothing to do"); return 1; }
        if (!rptrWb || reinterpret_cast<uintptr_t>(rptrWb) < kKernelHalfBase) {
            HWLOG("kiq-enable: +0xb0 NULL; enable() writes through it - REFUSING"); return 0;
        }
        if (!tailWb || reinterpret_cast<uintptr_t>(tailWb) < kKernelHalfBase) {
            HWLOG("kiq-enable: +0xc8 NULL; enable() writes through it - REFUSING"); return 0;
        }
        if (!doorbell || reinterpret_cast<uintptr_t>(doorbell) < kKernelHalfBase) {
            HWLOG("kiq-enable: +0xc0 NULL; writeTail dereferences it on the first submit "
                  "( panicked exactly there) - REFUSING. Run pm4powerup first so "
                  "startKIQ stores a doorbell."); return 0;
        }

        typedef uint64_t (*EnableFn)(void *);
        const uint64_t rv = reinterpret_cast<EnableFn>(fn)(ring);
        const uint8_t after = *reinterpret_cast<volatile uint8_t *>(r + kRingEnabledOff);
        HWLOG("kiq-enable: enable() returned %llu ; ring->0xa8 %u -> %u -> %s",
              (unsigned long long)rv, before, after,
              (after & 1) ? "*** KIQ RING ENABLED - submitKIQFrame should stop refusing ***"
                          : "still disabled");
        return (after & 1) ? 1u : 0u;
    }
    HWLOG("kiq-enable: no PM4 engine (no slot with +0x348 == 5)");
    return 0;
}
