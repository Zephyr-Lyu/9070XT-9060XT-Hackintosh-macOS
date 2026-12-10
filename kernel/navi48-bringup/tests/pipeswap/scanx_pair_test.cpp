// Host test of the PAIRED mode of dcn/navi48_scanx_flow.h (option 4, stage 3): the 4K as the second display at 120 / 144 / 160 Hz,
// OTG1 over HUBP1 (left half) + HUBP3 (right half). A fake register file with a group lock that latches both halves on unlock.
#include <cstdio>
#include <cstdint>
#include <cstdarg>
#include <map>
#include <vector>
#include "dcn/navi48_scanx_flow.h"
static int fails = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); ++fails; } } while (0)
using namespace n48scanx;

constexpr uint64_t LO = 0x8000000000ull, HI = LO + 0x40000000ull, A = LO, B = LO + 0x2000000ull, BO = LO + 0x10000000ull;

struct Base {
    const XDesc *d = nullptr;
    std::map<uint32_t, uint32_t> r;
    std::vector<uint32_t> writes;          // addresses written, in order
    bool held = false, leftOnly = false;
    unsigned latches = 0;
    uint64_t t = 1000000000ull;
    uint32_t gate() { return 0u; }
    uint32_t rd(uint32_t a) { auto it = r.find(a); return it == r.end() ? 0u : it->second; }
    bool wr(uint32_t a, uint32_t v) { if (!write_reg_ok(*d, a)) return false; writes.push_back(a); r[a] = v; if (!held) latch(); return true; }
    void latch() {                         // what the hardware latches at the frame boundary once nothing holds it
        ++latches;
        r[d->regEarlyLo] = r[d->regAddr]; r[d->regEarlyHi] = r[d->regAddrHigh];
        if (d->paired && !leftOnly) { r[d->pEarlyLo] = r[d->pAddr]; r[d->pEarlyHi] = r[d->pAddrHigh]; }
    }
    uint64_t now_ns() { return t; }
    void sleep_ms(uint32_t ms) { t += ms * 1000000ull; r[d->regOtgFrame] += ms / 6u + 1u; }
    void lock() {} void unlock() {}
    uint32_t d2_stage() { return N48D2_PL_HELD; }
    uint32_t d2_cur() { return 0u; }
    uint64_t d2_mc(uint32_t i) { return i ? B : A; }
    void d2_set_cur_a() {}
    bool window(uint64_t *lo, uint64_t *hi) { *lo = LO; *hi = HI; return true; }
    bool start_watchdog(uint32_t) { return true; }
    void note(const char *, ...) {}
};
struct Fake : Base {
    bool lockOk = true; unsigned locks = 0, unlocks = 0; uint32_t lockedOtg = 99u;
    bool group_lock(uint32_t otg) { if (!lockOk) return false; held = true; ++locks; lockedOtg = otg; return true; }
    bool group_unlock(uint32_t otg) { if (!held || otg != lockedOtg) return false; held = false; ++unlocks; latch(); return true; }
};
struct NoLock : Base {};                   // an environment without the group lock

static XDesc desc4k(bool paired) {
    XDesc d = kDescMonA;
    d.w = 3840u; d.h = 2160u; d.pitchPx = 3840u; d.pitchReg = 3839u; d.bytes = 3840ull * 4u * 2160u; d.allocBytes = 507ull * 65536u;
    return paired ? desc_paired(d, 3u) : d;
}
template <class F> static void plane(F &f, const XDesc &d) {
    const uint32_t half = d.paired ? d.w / 2u : d.w;
    auto one = [&](uint32_t dim, uint32_t st, uint32_t pitch, uint32_t cfg, uint32_t tile, uint32_t ctl, uint32_t vmid, uint32_t flip, uint32_t cntl,
                   uint32_t lo, uint32_t hi, uint32_t elo, uint32_t ehi, uint32_t start) {
        f.r[dim] = half | (d.h << 16); f.r[st] = start; f.r[pitch] = d.pitchReg; f.r[cfg] = n48scan::kFmtArgb8888; f.r[tile] = 0u; f.r[ctl] = 0u;
        f.r[vmid] = 0u; f.r[flip] = 0u; f.r[cntl] = d.otgInst << 4; f.r[lo] = (uint32_t)A; f.r[hi] = (uint32_t)(A >> 32); f.r[elo] = (uint32_t)A; f.r[ehi] = (uint32_t)(A >> 32);
    };
    one(d.regViewDim, d.regViewStart, d.regPitch, d.regSurfConfig, d.regTiling, d.regSurfControl, d.regVmid, d.regFlipControl, d.regHubpCntl,
        d.regAddr, d.regAddrHigh, d.regEarlyLo, d.regEarlyHi, 0u);
    if (d.paired) one(d.pViewDim, d.pViewStart, d.pPitch, d.pSurfConfig, d.pTiling, d.pSurfControl, d.pVmid, d.pFlipControl, d.pHubpCntl,
                      d.pAddr, d.pAddrHigh, d.pEarlyLo, d.pEarlyHi, half);
    f.r[d.regOtgUpdLock] = 0u; f.r[d.regVmFault] = 0u; f.r[d.regOtgFrame] = 100u;
}
static uint64_t reg_slot(Fake &f, const XDesc &d, ScanX &x, uint64_t off) {
    uint64_t out[2] = {0, 0};
    const RegIn in{ true, BO, 0x8000000ull, off, d.w * 4u, d.w, d.h, n48scan::kFmtArgb8888 };
    const Excl ex{};
    CHECK(register_slot(f, d, x, in, ex, out) == n48scan::kOk);
    return out[0];
}

int main() {
    const XDesc P = desc4k(true), S = desc4k(false);

    // 1. The descriptor: the partner is HUBP3, 2 x 0xdc further on; the writer admits exactly the four address registers.
    CHECK(P.pAddr == P.regAddr + 2u * 0xdcu && P.pAddr == 0x34c0u + 0x89eu);     // HUBPREQ3_DCSURF_PRIMARY_SURFACE_ADDRESS (dcn_4_1_0_offset.h 0x89e)
    CHECK(P.pHubpCntl == 0x34c0u + 0x888u);                                       // HUBP3_DCHUBP_CNTL
    CHECK(write_reg_ok(P, P.pAddr) && write_reg_ok(P, P.pAddrHigh) && !write_reg_ok(S, P.pAddr) && !write_reg_ok(P, P.pFlipControl));
    CHECK(!kDescMonA.paired && !kDescMonB.paired);

    // 2. Acquire reads the two halves as ONE 3840-wide plane.
    Fake f; f.d = &P; plane(f, P);
    ScanX x{}; uint64_t out2[2] = {0, 0}, out3[3] = {0, 0, 0};
    CHECK(acquire(f, P, x, out2) == n48scan::kOk && x.acquired && out2[0] == A);
    CHECK(f.writes.empty() && f.locks == 0u);
    { Geom g; read_geom(f, P, &g); CHECK(g.w == 3840u && g.h == 2160u && g.pitchPx == 3840u); }

    // 3. Present: lock, both halves (HIGH then LOW each), readback, ONE unlock; the latch is seen only when both halves took it.
    const uint64_t s0 = reg_slot(f, P, x, 0u), s1 = reg_slot(f, P, x, 0x2000000ull);
    f.writes.clear();
    CHECK(present(f, P, x, s0, 0u, out3) == n48scan::kOk);
    CHECK(f.locks == 1u && f.unlocks == 1u && f.lockedOtg == 1u && !f.held);
    CHECK(f.writes.size() == 4u && f.writes[0] == P.regAddrHigh && f.writes[1] == P.regAddr && f.writes[2] == P.pAddrHigh && f.writes[3] == P.pAddr);
    CHECK(f.rd(P.pAddr) == (uint32_t)BO && f.rd(P.regAddr) == (uint32_t)BO);
    CHECK(poll_locked(f, P, x) && !x.tbl.pendActive);
    // The right half's flip still pending: not a latch.
    CHECK(present(f, P, x, s1, 0u, out3) == n48scan::kOk);
    f.r[P.pFlipControl] = kFlipPendingMask;
    CHECK(!poll_locked(f, P, x) && x.tbl.pendActive);
    f.r[P.pFlipControl] = 0u;
    CHECK(poll_locked(f, P, x) && !x.tbl.pendActive);

    // 4. One half still fetching the old surface: that slot is never programmed again (EARLIEST of EITHER half).
    f.leftOnly = true;
    CHECK(present(f, P, x, s0, 0u, out3) == n48scan::kOk);       // left latches s0, the right half keeps fetching s1
    CHECK(poll_locked(f, P, x));
    { uint64_t pr = 0, e1 = 0, e2 = 0; bool pd = false; CHECK(read_plane(f, P, &pr, &e1, &pd, &e2) && pd && e2 == BO + 0x2000000ull); }
    CHECK(present(f, P, x, s1, 0u, out3) == n48scan::kBusy);
    f.leftOnly = false; f.latch();

    // 5. The lock is not taken: nothing reaches the card, the restore of A is requested.
    f.lockOk = false; f.writes.clear();
    CHECK(present(f, P, x, s1, 0u, out3) == n48scan::kNotReady && f.writes.empty() && x.wantRestore);
    f.lockOk = true;
    // The restore of A writes both halves under a new lock and verifies once both settled on A.
    {
        uint64_t r[2] = {0, 0};
        CHECK(restore(f, P, x, "test", 0u, r) == 0u && r[0] == 1u && f.rd(P.pAddr) == (uint32_t)A && f.rd(P.regAddr) == (uint32_t)A && !f.held);
    }

    // 6. Acquire refuses a right half that does not continue the left one, and one bound to another OTG.
    {
        Fake g; g.d = &P; plane(g, P); g.r[P.pViewStart] = 0u; ScanX y{};
        CHECK(acquire(g, P, y, out2) != n48scan::kOk && y.lastAcquireWhy == kWhyGeometry);
        Fake h; h.d = &P; plane(h, P); h.r[P.pHubpCntl] = 0u << 4; ScanX z{};
        CHECK(acquire(h, P, z, out2) != n48scan::kOk && z.lastAcquireWhy == kWhyHubp);
        Fake k; k.d = &P; plane(k, P); k.r[P.pEarlyLo] = (uint32_t)B; ScanX w{};
        CHECK(acquire(k, P, w, out2) != n48scan::kOk);
    }

    // 7. An environment without the group lock never writes a paired descriptor; the single descriptor never touches HUBP3 or a lock.
    {
        NoLock n; n.d = &P; plane(n, P); ScanX y{};
        CHECK(acquire(n, P, y, out2) == n48scan::kOk);
        y.tbl.s[0].used = true;
        CHECK(!write_addr(n, P, y, A, kModeRestore) && n.writes.empty());
        Fake s; s.d = &S; plane(s, S); ScanX z{};
        CHECK(acquire(s, S, z, out2) == n48scan::kOk);
        uint64_t r[2] = {0, 0};
        CHECK(restore(s, S, z, "test", 0u, r) == 0u && s.locks == 0u);
        for (uint32_t a : s.writes) CHECK(a == S.regAddr || a == S.regAddrHigh);
    }
    std::printf("%s\n", fails ? "FAILED" : "scanx paired mode: ok");
    return fails ? 1 : 0;
}
