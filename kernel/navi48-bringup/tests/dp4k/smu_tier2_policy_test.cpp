// Host unit tests for Tier 2 SMU shared-clock policy (smu_dp_shared_policy.h)
// and extended 750 / 782 MHz shared-clock controller transitions (navi48_dp_shared_clock.hpp).
#include <cstdio>
#include <cstdint>
#include "amd/smu_dp_shared_policy.h"
#include "amd/navi48_dp_shared_clock.hpp"

static int fails = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); ++fails; } } while (0)

using namespace n48shared;

struct World {
    uint32_t disp = 600000, dpp = 600000, dcf = 720000, dto[4] = { 0, 0, 0, 0 }, enabled = 1;
    uint32_t lastReqDisp = 0, lastReqDpp = 0, dtoWrites = 0, faults = 0;
    bool roundUp = false;
    uint64_t t = 1;
};
static bool w_guard(void *, const Lease &) { return true; }
static uint64_t w_now(void *p) { return ++static_cast<World *>(p)->t; }
static bool w_snapshot(void *p, Snapshot *s) {
    auto &w = *static_cast<World *>(p);
    *s = Snapshot{};
    s->clock = n48dal::Decoded{ true, true, true, 4500000u, w.disp, w.dpp, gridDid(w.disp), gridDid(w.dpp) };
    for (unsigned n = 0; n < 4; ++n) s->dto[n] = w.dto[n];
    s->knownMask = 15; s->enabledMask = w.enabled; s->dprefKHz = 720000; s->dtbKHz = 720000; s->dcfKHz = w.dcf;
    return true;
}
static bool w_floor(void *p, Domain d, uint32_t mhz, uint64_t, Write *out) {
    auto &w = *static_cast<World *>(p);
    uint32_t k = 0;
    if (mhz == 600u) k = w.roundUp ? 620689u : 600000u;
    else if (mhz == 720u) k = w.roundUp ? 750000u : 720000u;
    else if (mhz == 750u) k = w.roundUp ? 782608u : 750000u;
    else if (mhz == 782u) k = w.roundUp ? 818181u : 782608u;
    else return false;
    (d == Domain::Disp ? w.lastReqDisp : w.lastReqDpp) = mhz;
    (d == Domain::Disp ? w.disp : w.dpp) = k;
    *out = Write{ true, true, true, k };
    return true;
}
static bool w_dto(void *p, unsigned n, uint32_t expected, uint32_t next, uint64_t, bool *attempted) {
    auto &w = *static_cast<World *>(p);
    if (w.dto[n] != expected) return false;
    w.dto[n] = next; w.dtoWrites++; *attempted = true; return true;
}
static bool w_true(void *, const Lease &, uint64_t) { return true; }
static void w_fault(void *p, Fault) { static_cast<World *>(p)->faults++; }
static Io io_of(World &w) {
    return Io{ &w, w_guard, w_now, w_snapshot, w_floor, w_dto, w_true, w_fault, w_true };
}
static Snapshot snap(World &w) { Snapshot s{}; w_snapshot(&w, &s); return s; }

int main() {
    // 1. smu_dp_shared_policy::allow: Tier 1 (tier2=false) strictly refuses 750/782; Tier 2 allows when DPM max permits.
    const uint32_t pDisp600 = (6u << 16) | 600u, pDisp720 = (6u << 16) | 720u;
    const uint32_t pDisp750 = (6u << 16) | 750u, pDisp782 = (6u << 16) | 782u, pDisp800 = (6u << 16) | 800u;
    const uint32_t pDpp782  = (7u << 16) | 782u;
    const uint32_t kFw = 0x00685000u, kIf = 0x33u;
    CHECK(n48sharedpolicy::allow(1, 0x9, pDisp600, 1500, 1500, true, kFw, kIf, false) == n48dal::kAllow);
    CHECK(n48sharedpolicy::allow(1, 0x9, pDisp720, 1500, 1500, true, kFw, kIf, false) == n48dal::kAllow);
    CHECK(n48sharedpolicy::allow(1, 0x9, pDisp750, 1500, 1500, true, kFw, kIf, false) != n48dal::kAllow);
    CHECK(n48sharedpolicy::allow(1, 0x9, pDisp782, 1500, 1500, true, kFw, kIf, false) != n48dal::kAllow);
    CHECK(n48sharedpolicy::allow(1, 0x9, pDisp750, 1500, 1500, true, kFw, kIf, true) == n48dal::kAllow);
    CHECK(n48sharedpolicy::allow(1, 0x9, pDisp782, 1500, 1500, true, kFw, kIf, true) == n48dal::kAllow);
    CHECK(n48sharedpolicy::allow(1, 0x9, pDpp782,  1500, 1500, true, kFw, kIf, true) == n48dal::kAllow);
    CHECK(n48sharedpolicy::allow(1, 0x9, pDisp800, 1500, 1500, true, kFw, kIf, true) != n48dal::kAllow);  // never > 782
    CHECK(n48sharedpolicy::allow(1, 0x9, pDisp782, 780,  1500, true, kFw, kIf, true) != n48dal::kAllow);  // respects DPM maxDisp
    CHECK(n48sharedpolicy::allow(1, 0x9, pDpp782,  1500, 780,  true, kFw, kIf, true) != n48dal::kAllow);  // respects DPM maxDpp
    CHECK(n48sharedpolicy::allow(1, 0x9, pDisp782, 1500, 1500, false, kFw, kIf, true) != n48dal::kAllow); // requires current tables

    // 2. Plan::valid checks floorMhz whitelist and requiredKHz bounds.
    {
        Plan p{}; p.ownerMask = 9; p.mainMask = 9; p.noSecondary = true;
        p.requiredKHz[0] = 755000; p.requiredKHz[3] = 755000;
        p.floorMhz = 0;   CHECK(!valid(p));   // 755k exceeds default 720k
        p.floorMhz = 750; CHECK(!valid(p));   // 755k exceeds 750k
        p.floorMhz = 782; CHECK(valid(p));    // 755k <= 782.608k
        p.floorMhz = 800; CHECK(!valid(p));   // unlisted floor rejected
    }

    // 3. Controller 782 MHz (4K@170) raise & return from 600 MHz boot clocks (both exact DID 23 & +1 DID 22 round-up).
    const Lease lease{ 11u, 4u, 99u };
    for (int ru = 0; ru <= 1; ++ru) {
        World w; w.disp = w.dpp = 600000; w.dto[0] = 255u | (255u << 16); w.enabled = 1; w.roundUp = (ru != 0);
        Controller c;
        Plan p{}; p.ownerMask = 9; p.mainMask = 9; p.noSecondary = true; p.roundedDisplay = true; p.floorMhz = 782u;
        p.requiredKHz[0] = 755000; p.requiredKHz[3] = 755000;
        CHECK(c.raise(io_of(w), lease, p, 1000000u));
        CHECK(c.report().state == State::Held && c.report().first == Fault::None);
        CHECK(w.lastReqDisp == 782u && w.lastReqDpp == 782u);
        CHECK(w.disp == (ru ? 818181u : 782608u) && w.dpp == (ru ? 818181u : 782608u));
        CHECK(c.return60(1000000u) && c.report().state == State::Restored);
        CHECK(w.lastReqDisp == 600u && w.lastReqDpp == 600u);
        CHECK(w.disp == (ru ? 620689u : 600000u) && w.dpp == (ru ? 620689u : 600000u));
        CHECK(w.faults == 0);
    }

    // 4. External-floor (foreignClockRun 750 MHz) + Tier 2 782 MHz raise MUST return to 720 (750 MHz), NEVER 600 MHz.
    {
        World w; w.disp = w.dpp = 750000; w.dcf = 750000; w.dto[0] = 255u | (255u << 16); w.enabled = 1; w.roundUp = true;
        Controller c;
        CHECK(c.boot_rebase_external(snap(w), true) && c.external_floor());
        Plan p{}; p.ownerMask = 9; p.mainMask = 9; p.noSecondary = true; p.dcf750 = true; p.roundedDisplay = true; p.floorMhz = 782u;
        p.requiredKHz[0] = 755000; p.requiredKHz[3] = 755000;
        CHECK(c.raise(io_of(w), lease, p, 1000000u) && c.report().state == State::Held);
        CHECK(w.disp == 818181u && w.dpp == 818181u);
        CHECK(c.return60(1000000u) && c.report().state == State::Restored);
        CHECK(w.lastReqDisp == 720u && w.lastReqDpp == 720u); // NEVER 600 MHz under extFloor!
        CHECK(w.disp == 750000u && w.dpp == 750000u && w.faults == 0);
    }

    // 5. VCN55 / VCN56 / VCN57 admission under Tier 2 (OneDisplay ownerMask=9 & Pipe1Dp165 ownerMask=11, DID 22..25).
    {
        CHECK(!n48vcn55::dppDidOk(23u, false) && !n48vcn55::dppDidOk(22u, false));
        CHECK(n48vcn55::dppDidOk(24u, false) && n48vcn55::dppDidOk(25u, false));
        CHECK(n48vcn55::dppDidOk(22u, true) && n48vcn55::dppDidOk(23u, true) &&
              n48vcn55::dppDidOk(24u, true) && n48vcn55::dppDidOk(25u, true));
        CHECK(!n48vcn55::dppDidOk(21u, true) && !n48vcn55::dppDidOk(26u, true) && !n48vcn55::dppDidOk(30u, true));

        uint32_t eh = 0, ev = 0, es = 0;
        CHECK(n48vcn55::legacyMainTiming(160u, false, eh, ev, es) && eh == 3935u && ev == 2229u && es == 69u);
        CHECK(!n48vcn55::legacyMainTiming(144u, false, eh, ev, es) && n48vcn55::legacyMainTiming(144u, true, eh, ev, es));
        CHECK(!n48vcn55::legacyMainTiming(170u, true, eh, ev, es) && !n48vcn55::legacyMainTiming(165u, true, eh, ev, es));

        // Verify pipe1Dto matches n48dto::plan across rest bases (600000, 620689, extFloor 720000, 750000) and references.
        const uint32_t bases[] = { 600000u, 620689u, 720000u, 750000u };
        const uint32_t refs[]  = { 720000u, 750000u, 782608u, 818181u };
        for (uint32_t base : bases) {
            for (uint32_t ref : refs) {
                if (ref < base) continue;
                if ((ref == 720000u || ref == 750000u) && base >= 720000u) continue; // legacy 720/750 did not use extFloor
                const auto pl = n48dto::plan(base, ref, base, n48dto::OldPipe{ true, true, 255u, 255u });
                CHECK(pl.status == n48dto::Status::Planned);
                const uint32_t word = pl.phase | (pl.modulo << 16);
                CHECK(n48vcn55::pipe1Dto(word, ref));
                CHECK(!n48vcn55::pipe1Dto(word ^ 1u, ref));
            }
        }

        CHECK(n48vcn56::steadyDid(n48vcn55::OneDisplay) == 24u && n48vcn56::powerCycleProven(n48vcn55::OneDisplay));
        CHECK(n48vcn56::steadyDid(n48vcn55::Pipe1Dp165) == 24u && n48vcn56::powerCycleProven(n48vcn55::Pipe1Dp165));

        const uint32_t ownerMasks[] = { 9u, 11u };
        for (uint32_t owners : ownerMasks) {
            for (int ru = 0; ru <= 1; ++ru) {
                World w; w.disp = w.dpp = 600000; w.dcf = 750000; w.roundUp = (ru != 0);
                w.dto[0] = 255u | (255u << 16);
                if (owners == 11u) { w.dto[1] = 255u | (255u << 16); w.enabled = 3u; } else w.enabled = 1u;
                Controller c;
                Plan p{}; p.ownerMask = owners; p.mainMask = 9; p.noSecondary = true;
                p.dcf750 = true; p.roundedDisplay = true; p.floorMhz = 782u;
                p.requiredKHz[0] = 755000; p.requiredKHz[3] = 755000;
                CHECK(c.raise(io_of(w), lease, p, 1000000u));
                w.enabled |= 8u; // ODM 2:1 second pipe enabled (pipes 0+3 -> 9, or 0+1+3 -> 11)
                Snapshot sSteady = snap(w);
                CHECK(c.begin_vcn57(sSteady, lease) && c.held_dcf57() == 750000u);
                // Powered VCN window: SMU moves DCFCLK up to 1800 MHz (DID 10).
                Snapshot sPowered = sSteady; sPowered.dcfKHz = 1800000u;
                CHECK(c.accepts_retained_snapshot(sPowered, 24u, true));
                CHECK(c.accepts_held_snapshot(sPowered, true));
                // PowerDownVcn lands on either 750000 (DID 24) or 720000 (DID 25); recapture accepts and locks it.
                Snapshot sLanded = sSteady; sLanded.dcfKHz = 720000u;
                CHECK(c.recapture_vcn57(sLanded, lease, 10u, 11u) && c.held_dcf57() == 720000u);
            }
        }
    }

    std::printf("smu_tier2_policy_test: %s\n", fails ? "FAILED" : "ok");
    return fails ? 1 : 0;
}
