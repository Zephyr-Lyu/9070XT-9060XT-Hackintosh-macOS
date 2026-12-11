// Host test of the shared clock controller's external-floor rule (amd/navi48_dp_shared_clock.hpp, option 4 stage 6): beside a foreign
// main display the boot's floors (750000 / 750000) are another owner's and stay for the boot. A raise starts from them, a return or a
// cancellation restores the DTOs only and never sends a 600 MHz floor. Without the rule the controller behaves as before.
#include <cstdio>
#include <cstdint>
#include "amd/navi48_dp_shared_clock.hpp"
static int fails = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); ++fails; } } while (0)
using namespace n48shared;

struct World {
    uint32_t disp = 600000, dpp = 600000, dcf = 720000, dto[4] = { 0, 0, 0, 0 }, enabled = 0;
    uint32_t floors720 = 0, floors600 = 0, dtoWrites = 0, faults = 0; uint64_t t = 1;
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
    const uint32_t k = mhz == 720 ? 750000u : 620689u;      // this firmware rounds one DFS step up
    (mhz == 720 ? w.floors720 : w.floors600)++;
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
static Io io_of(World &w) { Io i{}; i.ctx = &w; i.guard = w_guard; i.now = w_now; i.snapshot = w_snapshot; i.floor = w_floor; i.dto = w_dto;
                            i.measured60_165 = w_true; i.retainFault = w_fault; i.preparation60_165 = w_true; return i; }
static Snapshot snap(World &w) { Snapshot s{}; w_snapshot(&w, &s); return s; }
// The plan in the HARDWARE frame for "the 4K on pipes 1 + 3, the main display on pipe 0" (n48view::pipe_mask of the engine's 11 / 9).
static Plan plan4k2() { Plan p{}; p.ownerMask = 11; p.mainMask = 10; p.hdmiMask = 0; p.requiredKHz[1] = 705882; p.requiredKHz[3] = 705882; p.dcf750 = true; p.roundedDisplay = true; p.noSecondary = true; return p; }

int main() {
    const Lease lease{ 7u, 3u, 21u };
    // The DTO words as "phase | modulo << 16": pipe 0 (the 1080p) 1/4 of the reference, pipe 1 (the 4K60) 3/4.
    constexpr uint32_t kMain = 1u | (4u << 16), k4k60 = 3u | (4u << 16);

    // 1. External floors: raise, return, another raise, cancellation. Never a 600 MHz floor.
    {
        World w; w.disp = w.dpp = 750000; w.dcf = 750000; w.dto[0] = kMain; w.dto[1] = k4k60; w.enabled = 3;
        Controller c;
        CHECK(!c.external_floor() && !c.rest_ok(750000) && c.rest_ok(600000) && c.rest_ok(620689));
        CHECK(c.boot_rebase_external(snap(w), true) && c.external_floor() && c.base_disp_khz() == 750000 && c.base_dpp_khz() == 750000);
        CHECK(c.rest_ok(750000) && c.rest_ok(720000) && c.rest_ok(600000) && !c.rest_ok(533250));
        CHECK(!c.boot_rebase_external(snap(w), true));                                   // once
        CHECK(c.raise(io_of(w), lease, plan4k2(), 1000000u) && c.report().state == State::Held && c.report().first == Fault::None);
        CHECK(w.floors720 == 2 && w.floors600 == 0 && w.disp == 750000 && w.dpp == 750000);
        {   // the main display keeps (at least) its clock: its word is re-planned on the same reference, never lower
            const uint32_t ph0 = w.dto[0] & 255u, mo0 = (w.dto[0] >> 16) & 255u;
            CHECK(mo0 != 0u && (uint64_t)750000u * ph0 / mo0 >= 187500u && (uint64_t)750000u * ph0 / mo0 <= 190000u);
        }
        CHECK(w.dto[1] != k4k60 && w.dto[3] != 0u);                                      // the 4K's two pipes carry the pair's clock
        const uint32_t ph1 = w.dto[1] & 255u, mo1 = (w.dto[1] >> 16) & 255u;
        CHECK(mo1 != 0u && (uint64_t)750000u * ph1 / mo1 >= 705882u);
        CHECK(c.return60(1000000u) && c.report().state == State::Restored && c.report().first == Fault::None);
        CHECK(w.floors600 == 0 && w.floors720 == 2 && w.disp == 750000 && w.dpp == 750000);   // the floors stay: the 4K60 runs on them
        CHECK(w.dto[0] == kMain && w.dto[1] == k4k60 && w.dto[3] == 0u);                  // the DTOs are the original ones again
        CHECK(c.report().restDispKHz == 750000 && c.report().restDppKHz == 750000);
        CHECK(c.rearm_after_restored() && c.report().state == State::Fresh && c.external_floor());
        CHECK(c.raise(io_of(w), lease, plan4k2(), 1000000u) && c.report().state == State::Held && w.floors600 == 0 && w.floors720 == 4);
        CHECK(c.cancelPrepare(1000000u) && c.report().state == State::Cancelled && c.report().cancelComplete);
        CHECK(w.floors600 == 0 && w.disp == 750000 && w.dpp == 750000 && w.dto[1] == k4k60 && w.dto[3] == 0u && w.faults == 0);
    }
    // 2. The rule is refused where it does not describe the hardware.
    {
        World w; w.disp = w.dpp = 600000; w.dto[0] = kMain; w.enabled = 1;
        Controller c;
        CHECK(!c.boot_rebase_external(snap(w), true) && !c.external_floor());            // rest floors are not external floors
        w.disp = 750000; CHECK(!c.boot_rebase_external(snap(w), true));                  // only one domain raised
        w.dpp = 750000; w.dcf = 750000; CHECK(!c.boot_rebase_external(snap(w), false));  // DCF 750000 without the 750 plan
        Snapshot s = snap(w); s.dtbKHz = 600000; CHECK(!c.boot_rebase_external(s, true));
        s = snap(w); s.knownMask = 7; CHECK(!c.boot_rebase_external(s, true));
        s = snap(w); s.clock.dentAgree = false; CHECK(!c.boot_rebase_external(s, true));
        CHECK(c.boot_rebase_external(snap(w), true));
    }
    // 3. Without the rule: unchanged. A raise from 600 MHz, a return that sends the two 600 MHz floors.
    {
        World w; w.dto[0] = 5u | (6u << 16); w.dto[1] = 1u | (2u << 16); w.enabled = 3;   // 500 MHz and 300 MHz at 600
        Controller c;
        Plan p{}; p.ownerMask = 11; p.mainMask = 9; p.requiredKHz[0] = 705882; p.requiredKHz[3] = 705882; p.roundedDisplay = true; p.noSecondary = true;
        CHECK(c.raise(io_of(w), lease, p, 1000000u) && c.report().state == State::Held && w.floors720 == 2 && w.disp == 750000);
        CHECK(c.return60(1000000u) && c.report().state == State::Restored && w.floors600 == 2 && w.disp == 620689 && w.dpp == 620689);
        CHECK(c.report().restDispKHz == 620689 && c.rearm_after_restored() && !c.external_floor());
    }
    // 4. S3 rebase across Fresh & Restored with and without external floors, including cold DENTIST and Tier 2 (782 MHz) raise.
    {
        // 4a. Non-extFloor controller: Fresh accepts 600/620.689 MHz and rejects 750 MHz.
        World w; w.disp = w.dpp = 620689; w.dto[0] = kMain; w.dto[1] = k4k60; w.enabled = 3;
        Controller c;
        Snapshot s = snap(w); s.clock.dentAgree = false; s.dentist = 0x64190064u;
        CHECK(c.s3_rebase(s) && c.base_disp_khz() == 620689 && c.base_dpp_khz() == 620689 && c.s3_cold_dentist());
        CHECK(c.round_precheck(s, false) == 0u);
        w.disp = w.dpp = 750000;
        CHECK(!c.s3_rebase(snap(w))); // 750 MHz rejected without extFloor
    }
    {
        // 4b. External-floor controller sleeping in Fresh (before round 1) then raising (Tier 1 & Tier 2) after S3.
        World w; w.disp = w.dpp = 750000; w.dcf = 750000; w.dto[0] = kMain; w.dto[1] = k4k60; w.enabled = 3;
        Controller c;
        CHECK(c.boot_rebase_external(snap(w), true));
        // Simulate S3 resume where external 720 MHz floors gave 720000/720000 (different from boot 750000) with cold DENTIST.
        w.disp = w.dpp = 720000;
        Snapshot s = snap(w); s.clock.dentAgree = false; s.dentist = 0x64190064u;
        CHECK(c.s3_rebase(s) && c.report().state == State::Fresh && c.base_disp_khz() == 720000 && c.base_dpp_khz() == 720000 && c.s3_cold_dentist());
        CHECK(c.round_precheck(s, true) == 0u);
        CHECK(c.raise(io_of(w), lease, plan4k2(), 1000000u) && c.report().state == State::Held && w.floors600 == 0 && w.floors720 == 2);
        // s3_rebase must reject while Held
        CHECK(!c.s3_rebase(snap(w)));
        CHECK(c.return60(1000000u) && c.report().state == State::Restored && w.floors600 == 0);
        // Simulate second S3 resume while Restored, re-applying external 720 MHz -> 750000/750000, then Tier 2 (782 MHz) raise!
        w.disp = w.dpp = 750000;
        CHECK(c.s3_rebase(snap(w)) && c.report().restDispKHz == 750000 && c.report().restDppKHz == 750000);
        CHECK(c.rearm_after_restored() && c.report().state == State::Fresh && c.base_disp_khz() == 750000 && c.base_dpp_khz() == 750000);
        auto w782_floor = [](void *p, Domain d, uint32_t mhz, uint64_t, Write *out) -> bool {
            auto &ww = *static_cast<World *>(p);
            const uint32_t k = mhz == 782 ? 782608u : (mhz == 720 ? 750000u : 620689u);
            if (mhz == 720) ww.floors720++; else if (mhz == 600) ww.floors600++;
            (d == Domain::Disp ? ww.disp : ww.dpp) = k;
            *out = Write{ true, true, true, k };
            return true;
        };
        Io io2 = io_of(w); io2.floor = w782_floor;
        Plan p2 = plan4k2(); p2.floorMhz = 782; p2.requiredKHz[1] = 752000; p2.requiredKHz[3] = 752000;
        CHECK(c.raise(io2, lease, p2, 1000000u) && c.report().state == State::Held && w.disp == 782608 && w.dpp == 782608);
        CHECK(c.return60(1000000u) && c.report().state == State::Restored && w.floors600 == 0 && w.disp == 750000 && w.dpp == 750000);
    }
    std::printf("extfloor_clock_test: %s\n", fails ? "FAILED" : "ok");
    return fails ? 1 : 0;
}
