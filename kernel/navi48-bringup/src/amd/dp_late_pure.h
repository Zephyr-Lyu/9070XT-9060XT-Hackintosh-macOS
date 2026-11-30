//
//  dp_late_pure.h - roadmap-4k160 0.0.810 (phase C2b + C2c): a DP 160 frame that is late or stale is SKIPPED, not fatal,
//  and an automatic recovery no longer closes the DP 160 paths for the rest of the boot.
//
//  C2b. A DP PRESENT waits until WindowServer's own last submission has retired (all sessions share ONE in-order ring).
//  Until 0.0.809 a 500 ms deadline then shut the DP output for the boot (state 4, retain, NotReady, metal FAIL CLOSED), so
//  ONE application job longer than 500 ms killed DP 160, long before the 2 s hang detection could recover anything. Now the
//  ring wait has its own 400 ms budget; when only the ring is late (everything else healthy, nothing copied into the slot
//  yet) the frame is skipped: Timeout, the slot stays the user's, the output stays up. Metal 42 skips that frame and tries
//  the next one; metal before 42 treats Timeout like today's NotReady.
//  C2c. 0.0.627..0.0.809 set a STICKY flag at the first recovery and refused every later DP pause / snapshot / frame / cursor
//  check, so at live 160 the first recovery shut the output and return-to-60 was impossible for the boot. The reason was
//  sound: after a MES RESET the probe fence retires the sequence numbers that were queued behind the guilty job whether the
//  CP executed them or dropped them. Now only THOSE numbers are ambiguous: the window [lo, hi] = (retired at the recovery's
//  start, its probe], widened over every recovery of the boot. A completion "retired >= seq" proves the work of seq iff seq
//  lies outside that window; a drain once proven stays proven.
//  Pure: no kernel header. tests/c2_late_test.cpp drives these very functions.
//
#pragma once
#include <stdint.h>

namespace n48late {

constexpr uint64_t kFrameDeadlineNs = 500000000ull;   // the whole PRESENT (ring wait, copy, flip): unchanged
constexpr uint64_t kFenceBudgetNs   = 400000000ull;   // of which the ring wait may take this much; the rest is the copy's
static_assert(kFenceBudgetNs < kFrameDeadlineNs, "the copy keeps a share of the frame deadline");
// 0.0.811: the copy gets its OWN deadline, taken when it starts. 0.0.810 passed the PRESENT's 500 ms deadline: the wait loop can
// get the session lock only after WindowServer's own Submit (which holds that lock while it waits for ring space behind a long
// application job) returns, so the deadline was often already gone - and a copy that misses its deadline poisons the copy path.
constexpr uint64_t kCopyBudgetNs = 100000000ull;
// 0.0.811 (live 15:20:54 on 0.0.810: `mtl spin` 583 ms -> the loop got the lock after 586 ms, `early` was false, the frame was
// FATAL before the verdict ran). Time alone is never fatal now: the verdict below decides with the time it is given.

// ---- C2c: the ambiguous window ------------------------------------------------------------------------------------------
struct Window { uint64_t lo, hi; };   // hi == 0: no recovery this boot
// A recovery starts: retiredAt = the retired seqno read under the ring lock before the RESET, probe = its probe seqno.
constexpr Window widen(Window w, uint64_t retiredAt, uint64_t probe) {
    const uint64_t lo = retiredAt + 1ull;
    return w.hi == 0ull ? Window{ lo, probe } : Window{ lo < w.lo ? lo : w.lo, probe > w.hi ? probe : w.hi };
}
// "retired >= seq" is a genuine completion of seq's work.
constexpr bool seq_genuine(Window w, uint64_t seq) { return w.hi == 0ull || seq < w.lo || seq > w.hi; }
// The pause drain (rendering before the ACK) completed: proven earlier, or retired now outside the window. The caller reads
// `retired` BEFORE it reads the window (a recovery publishes the window before its RESET), and keeps `proven` sticky.
constexpr bool drain_ok(bool proven, Window w, uint64_t retired, uint64_t drainSeq) {
    return proven || (retired != UINT64_MAX && retired >= drainSeq && seq_genuine(w, drainSeq));
}

// ---- C2b: the PRESENT ring wait ---------------------------------------------------------------------------------------
enum Verdict : uint32_t { kWait = 0u, kReady = 1u, kFatal = 2u, kSkipLate = 3u, kSkipStale = 4u };
// healthy: the frame's token, the busy reservation, the plane / producer health, a valid writeback, a good status read,
// acquired, no status flags (exactly 0.0.809's `ok` without its deadline term). slotFree: no pending flip, not the front
// slot, the slot used and reusable (0.0.809's `ready` without the fence). retired: the ring's retired seqno, target: the
// WindowServer session's emitted count at the PRESENT.
//   * not healthy or HUNG: fatal (unchanged: the output's state is unknown)
//   * the frame's work retired only through a recovery probe (target inside the window): skip (its pixels are unproven)
//   * fence retired and the slot free: ready (copy, then flip)
//   * past the ring budget: the fence still late = skip; the fence done but the slot not free = fatal (a flip that does not
//     complete in 400 ms is a display fault, exactly as before)
//   * else wait
constexpr uint32_t present_verdict(bool healthy, bool hung, Window w, uint64_t retired, uint64_t target, bool slotFree,
                                   uint64_t now, uint64_t fenceDeadline) {
    if (!healthy || hung) return kFatal;
    const bool fenced = retired >= target;
    if (fenced && !seq_genuine(w, target)) return kSkipStale;
    if (fenced && slotFree) return kReady;
    if (now >= fenceDeadline) return fenced ? (uint32_t)kFatal : (uint32_t)kSkipLate;
    return kWait;
}
constexpr bool is_skip(uint32_t v) { return v == kSkipLate || v == kSkipStale; }

} // namespace n48late
