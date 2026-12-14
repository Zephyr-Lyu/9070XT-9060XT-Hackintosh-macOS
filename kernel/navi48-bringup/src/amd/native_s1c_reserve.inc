// native_s1c_reserve.inc - part of native_s1c.cpp (0.1.165): card memory that applications cannot take from WindowServer.
// The rules are native_reserve_pure.h (host-tested: tests/wsreserve_test.cpp). Everything here reads what the allocators report as
// free and the per-session counts that already exist (Session::vramBytes, Session::nblk); there is no counter of its own to give
// back, so a free, a close, a recovery or a reclaimed slot need nothing from this file. Callers hold gCliLock (the pools' lock),
// except the QueryInfo report, which is a diagnostic read like the numbers beside it.

// The floor, latched from boot-arg navi48-wsreserve at the first use (the pools exist by then: every caller is behind an open).
static volatile UInt32 gWsReserveLatch; static uint64_t gWsReserveFloor;
static uint64_t wsreserve_floor() {
    if (__atomic_load_n(&gWsReserveLatch, __ATOMIC_ACQUIRE) == 0u) {
        uint32_t v = 0;
        const bool present = PE_parse_boot_argn("navi48-wsreserve", &v, sizeof(v));
        const uint64_t vis = gCtx->gmc.vram_alloc.size();
        gWsReserveFloor = n48native::reserve::floor_bytes(present, v, vram_total());
        __atomic_store_n(&gWsReserveLatch, 1u, __ATOMIC_RELEASE);
        if (gWsReserveFloor == 0ull) N1C_LOG("boot-arg navi48-wsreserve=0: no card memory is kept back for WindowServer (applications may fill the pools, as before 0.1.165)");
        else N1C_LOG("boot-arg navi48-wsreserve %s: applications leave WindowServer %llu MiB of VRAM (at least %llu MiB always free), %llu MiB of the CPU-visible pool, and hold at most %llu MiB of page tables together",
                     !present ? "absent" : (v >= n48native::reserve::kFloorMinMiB && v <= n48native::reserve::kFloorMaxMiB) ? "read" : "out of range 128..8192 (default used)",
                     (unsigned long long)(gWsReserveFloor >> 20), (unsigned long long)(n48native::reserve::headroom(gWsReserveFloor) >> 20),
                     (unsigned long long)(n48native::reserve::vis_keep(vis, gWsReserveFloor) >> 20), (unsigned long long)(n48native::reserve::pt_group_cap(vis, gWsReserveFloor) >> 20));
    }
    return gWsReserveFloor;
}
// VRAM held by WindowServer's open session(s), and page-table bytes held by every other session (a closed session holds none:
// its blocks went back to the reserve list; a dead slot that still holds blocks counts until it is reclaimed).
static uint64_t reserve_ws_held() {
    uint64_t held = 0;
    for (uint32_t i = 0; i < kMaxSessions; i++) { const Session *x = slot_ptr(i); if (x != nullptr && x->open && x->ws) held += x->vramBytes; }
    return held;
}
static uint64_t reserve_others_pt() {
    uint64_t blocks = 0;
    for (uint32_t i = 0; i < kMaxSessions; i++) { const Session *x = slot_ptr(i); if (x != nullptr && !x->ws) blocks += x->nblk; }
    return blocks * kArenaBlockBytes;
}
// Rule 4's kept part, latched from boot-arg navi48-appkeep at the first use (after the floor: it is off when the floor is).
static volatile UInt32 gAppKeepLatch; static uint64_t gAppKeep;
static uint64_t appkeep_bytes() {
    if (__atomic_load_n(&gAppKeepLatch, __ATOMIC_ACQUIRE) == 0u) {
        uint32_t v = 0;
        const bool present = PE_parse_boot_argn("navi48-appkeep", &v, sizeof(v));
        gAppKeep = n48native::reserve::app_keep_bytes(present, v, vram_total(), wsreserve_floor());
        __atomic_store_n(&gAppKeepLatch, 1u, __ATOMIC_RELEASE);
        if (gAppKeep == 0ull) N1C_LOG("boot-arg navi48-appkeep%s: no VRAM is kept for the applications that hold little (one application may take all that applications may take, as before 0.1.167)",
                                      (present && v == 0u) ? "=0" : " not applied (navi48-wsreserve=0)");
        else N1C_LOG("boot-arg navi48-appkeep %s: the last %llu MiB of the VRAM applications may take stay for sessions that hold less than that",
                     !present ? "absent" : (v >= n48native::reserve::kAppKeepMinMiB && v <= n48native::reserve::kAppKeepMaxMiB) ? "read" : "out of range 16..4096 (default used)", (unsigned long long)(gAppKeep >> 20));
    }
    return gAppKeep;
}
static inline uint64_t reserve_pool_free() { return gCtx->gmc.vram_alloc.bytes_free() + (gCtx->gmc.vram_alloc_hi.is_inited() ? gCtx->gmc.vram_alloc_hi.bytes_free() : 0ull); }

// Count both pools under the allocator lock, without a per-application budget.
bool n1c_vram_stats(const DeviceContext &dev, uint64_t &used, uint64_t &available) {
    if (!gCliLock || !IOLockTryLock(gCliLock)) return false;
    const bool ready = gCtx && gCtx->dev == &dev && gCtx->gmc.vram_alloc.is_inited();
    const uint64_t total = ready ? vram_total() : 0;
    available = ready ? reserve_pool_free() : 0;
    IOLockUnlock(gCliLock);
    if (!total || total > dev.vramSizeBytes || available > total) return false;
    used = total - available;
    return true;
}
static inline uint64_t reserve_need_free() { return n48native::reserve::need_free(wsreserve_floor(), reserve_ws_held()); }

// Refusals are counted per rule and logged bounded (the first 8, then every 1024th: n48native::g4::wsvram_log). `quiet`: the request
// continues in system memory, which the caller's spill accounting reports; it is still counted here.
enum ReserveRule : uint32_t { kRsvVram, kRsvVis, kRsvPtGroup, kRsvPtVis, kRsvVideo, kRsvVideoVis, kRsvShare, kRsvCount };
static uint64_t gReserveRefusals[kRsvCount];   // under gCliLock
static __attribute__((noinline)) void reserve_refused(ReserveRule k, const Session *s, uint64_t have, uint64_t need, uint64_t asked) {
    const uint64_t n = gReserveRefusals[k]++;
    if (!n48native::g4::wsvram_log(n)) return;
    static const char *const kWhat[kRsvCount] = { "VRAM kept free for WindowServer", "the CPU-visible pool's part kept for WindowServer", "the page-table cap of all applications together",
        "the CPU-visible pool's part kept for WindowServer (a new page-table block)", "VRAM kept free for WindowServer (a video session)",
        "the CPU-visible pool's part kept for WindowServer (a video session)", "VRAM kept for the applications that hold little" };
    if (k == kRsvShare) {   // 0.1.167 (rule 4): its own line, so a search for "kept for WindowServer" still counts only the first three rules
        N1C_LOG("memory kept for small applications: slot %u (%s) holds %llu KiB and asked %llu KiB; %llu KiB are free for applications, %llu KiB of them stay for sessions that hold less; refusal %llu of this kind (boot-arg navi48-appkeep)",
                s ? s->slot : 99u, s == nullptr ? "video" : __atomic_load_n(&s->app, __ATOMIC_RELAXED) ? "app" : "other", (unsigned long long)((s ? s->vramBytes : 0ull) >> 10), (unsigned long long)(asked >> 10),
                (unsigned long long)(have >> 10), (unsigned long long)(need >> 10), (unsigned long long)n + 1ull);
        return;
    }
    N1C_LOG("memory kept for WindowServer: %s: slot %u (%s) asked %llu KiB; %s %llu KiB, %s %llu KiB; refusal %llu of this kind (boot-arg navi48-wsreserve)",
            kWhat[k], s ? s->slot : 99u, s == nullptr ? "video" : __atomic_load_n(&s->app, __ATOMIC_RELAXED) ? "app" : "other", (unsigned long long)(asked >> 10),
            k == kRsvPtGroup ? "held" : "free", (unsigned long long)(have >> 10), k == kRsvPtGroup ? "cap" : "must stay free", (unsigned long long)(need >> 10), (unsigned long long)n + 1ull);
}
// Rule 1: may this session place `add` bytes in VRAM (either pool)?
static bool reserve_vram_ok(const Session *s, uint64_t add) {
    const bool multi = multi_on();
    if (!multi || s->ws) return true;
    const uint64_t free_ = reserve_pool_free(), need = reserve_need_free();
    if (n48native::reserve::vram_ok(multi, s->ws, free_, add, wsreserve_floor(), reserve_ws_held())) return true;
    reserve_refused(kRsvVram, s, free_, need, add);
    return false;
}
// Rule 4 (0.1.167), asked after rule 1 passed: may this session take `add` more bytes of VRAM, or is only the part kept for
// the sessions that hold little left? `s` == nullptr: a video session, which holds nothing here (its arenas are its first request).
static bool reserve_share_ok(const Session *s, uint64_t add) {
    const bool multi = multi_on();
    if (!multi || (s != nullptr && s->ws)) return true;
    const uint64_t keep = appkeep_bytes();
    if (keep == 0ull) return true;
    const uint64_t free_ = reserve_pool_free(), need = reserve_need_free();
    if (n48native::reserve::share_ok(multi, false, free_, add, need, s != nullptr ? s->vramBytes : 0ull, keep)) return true;
    reserve_refused(kRsvShare, s, n48native::reserve::report_free(free_, need), keep, add);
    return false;
}
// Rule 2: may this session cut `add` bytes from the CPU-visible pool (a visible buffer, or with `pt` a new page-table block)?
static bool reserve_vis_ok(const Session *s, uint64_t add, bool pt) {
    const bool multi = multi_on();
    if (!multi || s->ws) return true;
    const uint64_t free_ = gCtx->gmc.vram_alloc.bytes_free(), keep = n48native::reserve::vis_keep(gCtx->gmc.vram_alloc.size(), wsreserve_floor());
    if (n48native::reserve::vis_ok(multi, s->ws, free_, add, keep)) return true;
    reserve_refused(pt ? kRsvPtVis : kRsvVis, s, free_, keep, add);
    return false;
}
// Rule 3: may this session take one more page-table block (`carve`: it would be cut from the visible pool, not reused)?
static bool reserve_pt_ok(const Session *s, bool carve) {
    const bool multi = multi_on();
    if (!multi || s->ws) return true;
    const uint64_t held = reserve_others_pt(), cap = n48native::reserve::pt_group_cap(gCtx->gmc.vram_alloc.size(), wsreserve_floor());
    if (!n48native::reserve::pt_group_ok(multi, s->ws, held, kArenaBlockBytes, cap)) { reserve_refused(kRsvPtGroup, s, held, cap, kArenaBlockBytes); return false; }
    return !carve || reserve_vis_ok(s, kArenaBlockBytes, true);
}
// A video session's arenas (never WindowServer's): `total` bytes in all, `vis` of them certainly from the visible pool.
static bool reserve_video_ok(uint64_t total, uint64_t vis) {
    const bool multi = multi_on();
    if (!multi) return true;
    const uint64_t free_ = reserve_pool_free(), need = reserve_need_free();
    const uint64_t vfree = gCtx->gmc.vram_alloc.bytes_free(), keep = n48native::reserve::vis_keep(gCtx->gmc.vram_alloc.size(), wsreserve_floor());
    const bool vramOk = n48native::reserve::vram_ok(multi, false, free_, total, wsreserve_floor(), reserve_ws_held());
    if (vramOk && n48native::reserve::vis_ok(multi, false, vfree, vis, keep)) return reserve_share_ok(nullptr, total);   // 0.1.167 (rule 4): a video session is a small holder
    // 0.1.166: the line names the rule that refused (0.1.165 always printed the VRAM figures, also when the visible pool was the reason)
    if (vramOk) reserve_refused(kRsvVideoVis, nullptr, vfree, keep, vis); else reserve_refused(kRsvVideo, nullptr, free_, need, total);
    return false;
}
