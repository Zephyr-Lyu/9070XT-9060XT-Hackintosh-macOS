// HDMI47-BEGIN
// roadmap-4k160 hdmi47 (15 Nov 2026, reviewer's own work): HDMI rate change at the SAME pixel clock on the HDMI pipe (OTG2 / HUBP2).
// Card evidence (hdmi47/live-60.json, read-only dump of the running 1080p60 stage): 1080p60 (VIC 16) and 1080p50 (VIC 31) differ ONLY in
// OTG_H_TOTAL (2199 <-> 2639; blank start / end 2112 / 192, sync 0..44, every vertical field equal) and in the line-time field of the
// fetch scheduler HUBPREQ2 REFCYC_PER_HTOTAL (scales with H_TOTAL + 1: 163737 at 60 Hz, x 2640 / 2200 at 50 Hz). The stage's other DLG /
// TTU / VSTARTUP / VUPDATE / VREADY values are its own wide constants (e.g. MIN_TTU_VBLANK 27162) that stay valid for the longer line
// (a 50 Hz line lasts longer and needs less bandwidth). Pixel clock, PHY, link, plane, buffers, firmware, SMU: untouched.
// Write sequence = the main display's card-proven mode trial (navi48_modetrial_pure.h P2: Linux optc3_set_timing_double_buffer,
// optc3_lock / optc1_unlock, dcn30_wait_for_all_pending_updates) on OTG2. Host-tested (t888/tests/hdmi47_test.cpp).
#pragma once
#include <stdint.h>
namespace n48hrt {
struct Regs { uint32_t hTotal, refcyc, db, lock, sel, pipeUpd, frame, otgCtl, underflow; };
// abs dwords of the HDMI pipe (seg2 0x34C0 + DCN41 offsets of instance 2; known-fields.tsv rows 0 and 24)
constexpr Regs kOtg2{0x50EAu, 0x3CB5u, 0x511Cu, 0x5149u, 0x5150u, 0x515Eu, 0x510Du, 0x5103u, 0x4FAAu};
constexpr uint32_t kHMask = 0x7FFFu, kRefMask = 0x1FFFFFu;
constexpr uint32_t kDbPending = 0x231u, kDbDrrMask = 0x03000000u, kDbDrrShift = 24u;       // UPDATE / DRR / TIMING / VSTARTUP pending; DRR_TIMING_DBUF_UPDATE_MODE
constexpr uint32_t kLockReq = 0x1u, kLockStatus = 0x100u, kSelMask = 0x0E000000u, kSelShift = 25u, kPipePending = 0x10u;
constexpr uint32_t kOtgMasterEn = 0x1u, kUfStatus = 0x400u, kUfCurrent = 0x2000u;
constexpr uint32_t kUnreadable = 0xFFFFFFFFu;
enum Rc : uint32_t { Ok = 0, Off = 1, Arg = 2, Busy = 3, NotLit = 4, NotAt60 = 5, LockBusy = 6, LockTimeout = 7, Write = 8, Pending = 9,
                     Readback = 10, MeasureTarget = 11, MeasureRestore = 12, Latched = 13, Unreadable = 14, Underflow = 15 };
// DP51-BEGIN
constexpr uint32_t MainNot60 = 16u; // append-only diagnostic
// DP51-END
constexpr const char *rc_name(uint32_t r) {
// DP51-BEGIN
    if(r==MainNot60)return "main-display-not-verified-60Hz";
// DP51-END
    return r == Ok ? "OK" : r == Off ? "switch-off" : r == Arg ? "argument" : r == Busy ? "busy" : r == NotLit ? "hdmi-pipe-not-lit" :
           r == NotAt60 ? "not-the-60Hz-boot-raster" : r == LockBusy ? "lock-not-idle" : r == LockTimeout ? "lock-timeout" : r == Write ? "write-refused" :
           r == Pending ? "pending-timeout" : r == Readback ? "readback-mismatch" : r == MeasureTarget ? "target-rate-mismatch" :
           r == MeasureRestore ? "restore-rate-mismatch" : r == Latched ? "latched-off-this-boot" : r == Unreadable ? "unreadable" : r == Underflow ? "underflow" : "?";
}
struct Image { uint32_t hTotal, refcyc; };
// REFCYC_PER_HTOTAL for another H_TOTAL, scaled from the captured value (rounded); refuses a result outside the field
constexpr bool scale_refcyc(uint32_t refcyc, uint32_t hFrom, uint32_t hTo, uint32_t &out) {
    if (!refcyc || refcyc > kRefMask || hFrom >= kHMask || hTo >= kHMask) return false;
    const uint64_t v = ((uint64_t)refcyc * (hTo + 1u) + (hFrom + 1u) / 2u) / (hFrom + 1u);
    if (!v || v > kRefMask) return false;
    out = (uint32_t)v; return true;
}
struct Hw {
    void *ctx;
    uint32_t (*rd)(void *, uint32_t);
    bool (*wr)(void *, uint32_t, uint32_t);       // allowlisted write; false = refused (nothing written)
    uint64_t (*now_us)(void *);
    void (*sleep_ms)(void *, uint32_t);
    void (*spin_us)(void *, uint32_t);
};
struct Measure { uint32_t mhz, frames, us; bool ok; };
struct Report {
    uint32_t rc, step, db0, sel0, lockUs, pendUs, uf0, uf1, uf2;
    Image from, to, back;
    Measure m0, m1, m2;
};
// one frame edge: poll the 24-bit frame counter until it changes (<= 50 ms); time-stamped right at the change
inline bool edge(const Hw &hw, const Regs &r, uint32_t &frame, uint64_t &t) {
    const uint32_t f0 = hw.rd(hw.ctx, r.frame);
    if (f0 == kUnreadable) return false;
    const uint64_t t0 = hw.now_us(hw.ctx);
    for (;;) {
        const uint32_t f = hw.rd(hw.ctx, r.frame);
        const uint64_t n = hw.now_us(hw.ctx);
        if (f == kUnreadable) return false;
        if (((f ^ f0) & 0xFFFFFFu) != 0u) { frame = f & 0xFFFFFFu; t = n; return true; }
        if (n - t0 > 50000u) return false;
        hw.spin_us(hw.ctx, 50u);
    }
}
// rate between two frame edges about `ms` apart; error ~ the 50 us poll over >= 300 ms (< 0.02 %)
inline Measure measure(const Hw &hw, const Regs &r, uint32_t ms) {
    Measure m{0, 0, 0, false};
    uint32_t f0 = 0, f1 = 0; uint64_t t0 = 0, t1 = 0;
    if (!edge(hw, r, f0, t0)) return m;
    hw.sleep_ms(hw.ctx, ms > 25u ? ms - 25u : ms);
    if (!edge(hw, r, f1, t1) || t1 <= t0) return m;
    m.frames = (f1 - f0) & 0xFFFFFFu; m.us = (uint32_t)(t1 - t0);
    if (!m.frames || m.us < 200000u || m.us > 2000000u) return m;
    m.mhz = (uint32_t)((uint64_t)m.frames * 1000000000ull / m.us);
    m.ok = true; return m;
}
constexpr bool near(uint32_t mhz, uint32_t want) { return mhz + want / 50u >= want && mhz <= want + want / 50u; }   // +-2 %
inline bool upd(const Hw &hw, uint32_t a, uint32_t mask, uint32_t bits) {
    const uint32_t v = hw.rd(hw.ctx, a);
    if (v == kUnreadable) return false;
    if (!hw.wr(hw.ctx, a, (v & ~mask) | (bits & mask))) return false;
    const uint32_t b = hw.rd(hw.ctx, a);
    return b != kUnreadable && (b & mask) == (bits & mask);
}
// ONE image under the OTG2 master update lock with start-of-frame double buffering; the lock selector and the DRR mode go back to the captured values.
inline uint32_t apply(const Hw &hw, const Regs &r, const Image &img, Report &rep) {
    // the lock hardware must be idle: no request, no status, nothing pending (an earlier latch may still be completing: <= 100 ms)
    uint32_t db = 0, lk = 0, sel = 0, pu = 0;
    for (const uint64_t t0 = hw.now_us(hw.ctx);;) {
        db = hw.rd(hw.ctx, r.db); lk = hw.rd(hw.ctx, r.lock); sel = hw.rd(hw.ctx, r.sel); pu = hw.rd(hw.ctx, r.pipeUpd);
        if (db == kUnreadable || lk == kUnreadable || sel == kUnreadable || pu == kUnreadable) return Unreadable;
        if (!(db & kDbPending) && !(lk & (kLockReq | kLockStatus)) && !(pu & kPipePending)) break;
        if (hw.now_us(hw.ctx) - t0 > 100000u) return LockBusy;
        hw.spin_us(hw.ctx, 100u);
    }
    rep.db0 = db; rep.sel0 = sel;
    uint32_t rc = Ok;
    bool locked = false;
    do {
        if (!upd(hw, r.db, kDbDrrMask, 2u << kDbDrrShift)) { rc = Write; break; }
        if (!upd(hw, r.sel, kSelMask, 2u << kSelShift)) { rc = Write; break; }
        locked = true;
        if (!upd(hw, r.lock, kLockReq, kLockReq)) { rc = Write; break; }
        const uint64_t t0 = hw.now_us(hw.ctx);
        for (;;) {
            const uint32_t v = hw.rd(hw.ctx, r.lock);
            if (v != kUnreadable && (v & kLockStatus)) break;
            if (hw.now_us(hw.ctx) - t0 > 10000u) { rc = LockTimeout; break; }
            hw.spin_us(hw.ctx, 20u);
        }
        rep.lockUs = (uint32_t)(hw.now_us(hw.ctx) - t0);
        if (rc) break;
        if (!upd(hw, r.hTotal, kHMask, img.hTotal)) { rc = Write; break; }
        if (!upd(hw, r.refcyc, kRefMask, img.refcyc)) { rc = Write; break; }
    } while (false);
    if (locked) {                                  // always unlock what was locked, then wait for the latch (<= 100 ms)
        const bool un = upd(hw, r.lock, kLockReq, 0u);
        locked = false;
        const uint64_t t0 = hw.now_us(hw.ctx);
        for (;;) {
            const uint32_t d = hw.rd(hw.ctx, r.db), p = hw.rd(hw.ctx, r.pipeUpd), l = hw.rd(hw.ctx, r.lock);
            if (d != kUnreadable && p != kUnreadable && l != kUnreadable && !(d & kDbPending) && !(p & kPipePending) && !(l & kLockStatus)) break;
            if (hw.now_us(hw.ctx) - t0 > 100000u) { if (!rc) rc = Pending; break; }
            hw.spin_us(hw.ctx, 100u);
        }
        rep.pendUs = (uint32_t)(hw.now_us(hw.ctx) - t0);
        if (!un && !rc) rc = Write;
    }
    // the captured DRR mode and lock selector go back whatever happened above (both were read back before)
    if (!upd(hw, r.db, kDbDrrMask, db & kDbDrrMask) && !rc) rc = Write;
    if (!upd(hw, r.sel, kSelMask, sel & kSelMask) && !rc) rc = Write;
    if (rc) return rc;
    const uint32_t h = hw.rd(hw.ctx, r.hTotal), f = hw.rd(hw.ctx, r.refcyc);
    if (h == kUnreadable || f == kUnreadable || (h & kHMask) != img.hTotal || (f & kRefMask) != img.refcyc) return Readback;
    return Ok;
}
struct State { bool latched; };     // sticky for the boot once a restore could not be proven
// ---- REVIEW 928 (15 Nov): the rate table comes from the sink's EDID, for ANY monitor (no monitor names / ids).
// A candidate row is offered when the running pipe can show the SAME line and frame rate at its OWN pixel clock by stretching the line:
// same active size, same vertical timing (total / sync / blank) and polarity, the same sync width and back porch (counted in the row's own
// pixels, true for a CTA family such as 1080p24/25/30/50/60), progressive, and htotal' = row.htotal * running.pclk / row.pclk an exact integer
// longer than the running line's blank start. Only H_TOTAL (front porch) and the fetch scheduler's REFCYC_PER_HTOTAL change, exactly like
// 1080p50 vs 1080p60. On the Samsung (EDID 15 Nov): 50 (2640, already 148.5 MHz), 30 (2200 @ 74.25 -> 4400), 25 (2640 -> 5280),
// 24 (2750 -> 5500) — same horizontal / vertical frequencies as the CTA modes; the TMDS clock stays 148.5 MHz.
struct Timing { uint32_t pclkKHz, hActive, hTotal, hFront, hSync, vActive, vTotal, vFront, vSync; bool hPos, vPos, interlaced; };
constexpr uint32_t kMaxRates = 8u;
struct RateTable { uint32_t count; uint32_t htotal[kMaxRates], mhz[kMaxRates]; };   // index 0 = the running (boot) raster = mode id 1
constexpr uint32_t mhz_of(uint32_t pclkKHz, uint32_t ht, uint32_t vt) {
    return ht && vt ? uint32_t(((uint64_t)pclkKHz * 1000000ull + (uint64_t)ht * vt / 2u) / ((uint64_t)ht * vt)) : 0u;
}
inline RateTable build_rates(const Timing &run, const Timing *rows, uint32_t n) {
    RateTable t{};
    if (!run.pclkKHz || !run.hTotal || !run.vTotal || run.hTotal - 1u > kHMask) return t;
    t.count = 1; t.htotal[0] = run.hTotal; t.mhz[0] = mhz_of(run.pclkKHz, run.hTotal, run.vTotal);
    const uint32_t blankStart = run.hActive + run.hSync + (run.hTotal - run.hActive - run.hFront - run.hSync);   // = sync + back porch + active
    for (uint32_t i = 0; rows && i < n && t.count < kMaxRates; ++i) {
        const Timing &c = rows[i];
        if (c.interlaced || !c.pclkKHz || c.hActive != run.hActive || c.vActive != run.vActive || c.vTotal != run.vTotal ||
            c.vFront != run.vFront || c.vSync != run.vSync || c.hPos != run.hPos || c.vPos != run.vPos || c.hSync != run.hSync ||
            c.hTotal < c.hActive + c.hFront + c.hSync ||
            c.hTotal - c.hActive - c.hFront - c.hSync != run.hTotal - run.hActive - run.hFront - run.hSync) continue;   // back porch
        const uint64_t num = (uint64_t)c.hTotal * run.pclkKHz;
        if (num % c.pclkKHz) continue;
        const uint64_t h = num / c.pclkKHz;
        if (h <= blankStart || h - 1u > kHMask) continue;
        bool dup = false;
        for (uint32_t k = 0; k < t.count; ++k) dup = dup || t.htotal[k] == h;
        if (dup) continue;
        t.htotal[t.count] = (uint32_t)h; t.mhz[t.count] = mhz_of(run.pclkKHz, (uint32_t)h, run.vTotal); ++t.count;
    }
    for (uint32_t a = 1; a < t.count; ++a)          // highest refresh first after the running mode
        for (uint32_t b = a + 1; b < t.count; ++b)
            if (t.mhz[b] > t.mhz[a]) { const uint32_t h = t.htotal[a], m = t.mhz[a]; t.htotal[a] = t.htotal[b]; t.mhz[a] = t.mhz[b]; t.htotal[b] = h; t.mhz[b] = m; }
    return t;
}
constexpr uint32_t mode_h(const RateTable &t, uint32_t mode) { return mode >= 1u && mode <= t.count ? t.htotal[mode - 1u] - 1u : 0u; }
constexpr uint32_t mode_mhz(const RateTable &t, uint32_t mode) { return mode >= 1u && mode <= t.count ? t.mhz[mode - 1u] : 0u; }
inline uint32_t mode_of_h(const RateTable &t, uint32_t hreg) { for (uint32_t k = 0; k < t.count; ++k) if (t.htotal[k] - 1u == hreg) return k + 1u; return 0u; }
// The trial: the running (boot) raster -> mode `target`, measured, held `holdMs`, -> back to the captured image, measured. A failed target
// measurement returns at once; a failed or unproven restore latches the engine off for the boot (later requests refused without IO).
inline uint32_t trial(const Hw &hw, const Regs &r, State &s, const RateTable &t, uint32_t target, uint32_t holdMs, Report &rep) {
    rep = Report{};
    if (s.latched) return rep.rc = Latched;
    if (t.count < 2 || target < 2 || target > t.count) return rep.rc = Arg;
    rep.step = 1;
    const uint32_t ctl = hw.rd(hw.ctx, r.otgCtl), h = hw.rd(hw.ctx, r.hTotal), f = hw.rd(hw.ctx, r.refcyc), uf = hw.rd(hw.ctx, r.underflow);
    if (ctl == kUnreadable || h == kUnreadable || f == kUnreadable || uf == kUnreadable) return rep.rc = Unreadable;
    if (!(ctl & kOtgMasterEn)) return rep.rc = NotLit;
    rep.from = {h & kHMask, f & kRefMask}; rep.back = rep.from; rep.uf0 = uf;
    if (rep.from.hTotal != mode_h(t, 1)) return rep.rc = NotAt60;
    rep.to.hTotal = mode_h(t, target);
    if (!scale_refcyc(rep.from.refcyc, rep.from.hTotal, rep.to.hTotal, rep.to.refcyc)) return rep.rc = NotAt60;
    rep.step = 2; rep.m0 = measure(hw, r, 300u);
    if (!rep.m0.ok || !near(rep.m0.mhz, mode_mhz(t, 1))) return rep.rc = NotAt60;
    rep.step = 3;
    uint32_t rc = apply(hw, r, rep.to, rep);
    if (rc == Ok) {
        rep.step = 4; rep.m1 = measure(hw, r, 400u);
        if (!rep.m1.ok || !near(rep.m1.mhz, mode_mhz(t, target))) rc = MeasureTarget;
        else if (holdMs) hw.sleep_ms(hw.ctx, holdMs);
        rep.uf1 = hw.rd(hw.ctx, r.underflow);
    }
    if (rc == LockBusy || rc == Unreadable) return rep.rc = rc;     // nothing was written
    rep.step = 5;
    const uint32_t rb = apply(hw, r, rep.back, rep);
    rep.m2 = measure(hw, r, 400u);
    rep.uf2 = hw.rd(hw.ctx, r.underflow);
    if (rb != Ok || !rep.m2.ok || !near(rep.m2.mhz, mode_mhz(t, 1))) { s.latched = true; return rep.rc = (rb != Ok ? rb : MeasureRestore); }
    if (rc == Ok && rep.uf1 != kUnreadable && ((rep.uf1 & ~uf) & kUfStatus)) rc = Underflow;   // a NEW sticky underflow at the target rate
    rep.step = 6;
    return rep.rc = rc;
}
// ---- the macOS path (ABI 5 set_mode of the HDMI nub): mode ids = the rate table's rows (1 = the boot raster).
// Answers mirror N48_SMR_* (Navi48DisplayOps.h): OK = the requested mode scans and was measured; REFUSED / BUSY = nothing written;
// RESTORED = the change failed after a write, the old mode was written back AND measured; FAILED = not provable: latched for the boot.
constexpr uint32_t kSmrOk = 0u, kSmrRefused = 1u, kSmrBusy = 2u, kSmrRestored = 3u, kSmrFailed = 4u;
inline uint32_t set_mode(const Hw &hw, const Regs &r, State &s, const RateTable &t, uint32_t mode, uint32_t &now, Report &rep) {
    rep = Report{}; now = 0u;
    if (s.latched) return rep.rc = Latched, kSmrFailed;
    const uint32_t ctl = hw.rd(hw.ctx, r.otgCtl), h = hw.rd(hw.ctx, r.hTotal), f = hw.rd(hw.ctx, r.refcyc);
    if (ctl == kUnreadable || h == kUnreadable || f == kUnreadable) { rep.rc = Unreadable; return kSmrRefused; }
    const uint32_t cur = mode_of_h(t, h & kHMask);
    now = cur;
    if (!(ctl & kOtgMasterEn) || !cur) { rep.rc = !cur ? NotAt60 : NotLit; return kSmrRefused; }
    if (!mode_h(t, mode)) { rep.rc = Arg; return kSmrRefused; }
    if (mode == cur) { rep.rc = Ok; return kSmrOk; }
    rep.from = {h & kHMask, f & kRefMask}; rep.back = rep.from; rep.to.hTotal = mode_h(t, mode);
    if (!scale_refcyc(rep.from.refcyc, rep.from.hTotal, rep.to.hTotal, rep.to.refcyc)) { rep.rc = Arg; return kSmrRefused; }
    rep.uf0 = hw.rd(hw.ctx, r.underflow);
    rep.step = 3;
    uint32_t rc = apply(hw, r, rep.to, rep);
    if (rc == LockBusy || rc == Unreadable) { rep.rc = rc; return kSmrBusy; }      // nothing was written
    if (rc == Ok) {
        rep.step = 4; rep.m1 = measure(hw, r, 400u); rep.uf1 = hw.rd(hw.ctx, r.underflow);
        if (rep.m1.ok && near(rep.m1.mhz, mode_mhz(t, mode))) { now = mode; rep.step = 6; rep.rc = Ok; return kSmrOk; }
        rc = MeasureTarget;
    }
    rep.step = 5;
    const uint32_t rb = apply(hw, r, rep.back, rep);
    rep.m2 = measure(hw, r, 400u); rep.uf2 = hw.rd(hw.ctx, r.underflow);
    if (rb != Ok || !rep.m2.ok || !near(rep.m2.mhz, mode_mhz(t, cur))) { s.latched = true; now = 0u; rep.rc = rb != Ok ? rb : MeasureRestore; return kSmrFailed; }
    now = cur; rep.rc = rc; return kSmrRestored;
}
}  // namespace n48hrt
// HDMI47-END
