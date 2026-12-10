// Host test of dcn/navi48_dp2_engine_rows_pure.h (option 4, stage 4b): the 4K's 120 / 144 / 160 Hz rows of the second display.
#include <cstdio>
#include "dcn/navi48_dp2_engine_rows_pure.h"
static int fails = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); ++fails; } } while (0)
using namespace n48e2r;
using n48dpwant::Link;

int main() {
    const Gate on{ true, true, false, 3840u, 2160u };
    N48DispMode4 m{};
    // 1. The rows: only with every gate, only over the 3840x2160 plane, never Safe / Default.
    CHECK(offered(on));
    CHECK(!offered(Gate{ false, true, false, 3840u, 2160u }) && !offered(Gate{ true, false, false, 3840u, 2160u }));
    CHECK(!offered(Gate{ true, true, true, 3840u, 2160u }) && !offered(Gate{ true, true, false, 2560u, 1440u }));
    CHECK(!row(Gate{ true, false, false, 3840u, 2160u }, 0u, &m) && !row(on, 3u, &m));
    for (uint32_t k = 0; k < 3u; ++k) {
        CHECK(row(on, k, &m));
        CHECK(m.w == 3840u && m.h == 2160u && m.pitchBytes == 15360u && m.flags == N48_DM4_VALID && is_engine(m.id));
        const uint32_t hz = (m.refresh1616 + 0x8000u) >> 16;
        CHECK(hz == hz_of(m.id));                                   // 120 / 144 (143.85) / 160 from the rasters
        CHECK(m.id < 0x100u && m.id > 16u);                          // a rate id (below the drawing-size step), above the table's 1..16
    }
    CHECK(row(on, 2u, &m) && m.htotal == 3936u && m.vtotal == 2230u && m.pixHz == 1404370000ull);

    // 2. A selection is recorded, never programmed; the 60 row is the table's base row; any other table row is not ours.
    Selection s{};
    CHECK(select(s, kId160, 1u, 5u) && s.milliHz == 160000u && s.changes == 1u && s.atNs == 5u);
    CHECK(select(s, 1u, 1u, 6u) && s.milliHz == 60000u && s.changes == 2u);
    CHECK(!select(s, 3u, 1u, 7u) && s.changes == 2u);
    CHECK(!select(s, 1u, 0u, 7u));                                   // no base row known: nothing
    CHECK(select(s, kId144, 1u, 8u));
    const n48dpwant::Want w = want_of(s);
    CHECK(n48dpwant::valid(w) && w.active == 1u && w.milliHz == 144000u && w.changes == 3u);

    // 3. The reconciler of the main display drives the same engine from this want (every change goes through 60).
    {
        n48dpwant::Reconciler r;
        CHECK(r.decide(w, Link::Returned60, 8u + n48dpwant::SettleNs) == n48dpwant::Act::Round144);
        CHECK(r.decide(w, Link::Live160, 8u + n48dpwant::SettleNs) == n48dpwant::Act::Return60);
        CHECK(r.decide(w, Link::Live144, 8u + n48dpwant::SettleNs) == n48dpwant::Act::None);
    }

    // 4. mode_state: what the link does, not what was selected.
    CHECK(state(Link::Live160, s, 1u, false).now == kId160 && state(Link::Live160, s, 1u, false).flags == 0u);
    CHECK(state(Link::Busy, s, 1u, false).now == kId144 && state(Link::Busy, s, 1u, false).flags == N48_MST_BUSY);
    CHECK(state(Link::Returned60, s, 1u, false).now == 1u && state(Link::Returned60, s, 1u, false).flags == 0u);
    CHECK(state(Link::Returned60, s, 1u, true).flags == N48_MST_RECOVERED);  // macOS wanted 144, the engine gave up: back on 60
    CHECK(state(Link::Lost, s, 1u, false).now == 0u && state(Link::Lost, s, 1u, false).flags == N48_MST_FAILED);
    Selection sixty{};
    CHECK(state(Link::Busy, sixty, 1u, false).now == 1u);
    CHECK(state(Link::Returned60, sixty, 1u, true).flags == 0u);

    // 5. Table rows (the old engine's rates) only at 60 with 60 wanted.
    CHECK(table_change_ok(Link::Boot60, sixty) && table_change_ok(Link::Returned60, sixty));
    CHECK(!table_change_ok(Link::Live160, sixty) && !table_change_ok(Link::Busy, sixty) && !table_change_ok(Link::Returned60, s));
    // ---- stage 5: the boot decision ----
    {
        const BootFacts ok{ true, true, false, false, false, true, false, false, false, true, true, 2u, 3840u, 2160u, 533250u };
        CHECK(boot(ok) == Boot::On);
        BootFacts f = ok; f.route = false; CHECK(boot(f) == Boot::NoSwitch);
        f = ok; f.foreign = false; CHECK(boot(f) == Boot::MainNotForeign);          // the 4K is the main display: its own engine, no view
        f = ok; f.mainHdmi = true; CHECK(boot(f) == Boot::MainHdmi);
        f = ok; f.portSwap = true; CHECK(boot(f) == Boot::MainExchange);            // two exchanges cannot be stacked
        f = ok; f.irregular = true; CHECK(boot(f) == Boot::Irregular);
        f = ok; f.second = false; CHECK(boot(f) == Boot::NoSecond);
        f = ok; f.secondIdle = true; CHECK(boot(f) == Boot::SecondIdle);
        f = ok; f.secondHdmi = true; CHECK(boot(f) == Boot::SecondHdmi);
        f = ok; f.third = true; CHECK(boot(f) == Boot::ThirdDisplay);
        f = ok; f.secondQualified = false; CHECK(boot(f) == Boot::SecondNotQualified);
        f = ok; f.secondW = 1920u; f.secondH = 1080u; f.secondKhz = 148500u; CHECK(boot(f) == Boot::SecondTiming);   // the typed 1080p60 bring-up of 879
        f = ok; f.secondKhz = 594000u; CHECK(boot(f) == Boot::SecondTiming);
        f = ok; f.secondConnector = 1u; CHECK(boot(f) == Boot::SecondConnector);
        f = ok; f.secondConnector = 3u; CHECK(boot(f) == Boot::SecondConnector);
        f = ok; f.secondConnector = 0u; CHECK(boot(f) == Boot::On);
        f = ok; f.rates = false; CHECK(boot(f) == Boot::RatesOff);
        // Every refusal has its own text, and only On says "on".
        for (uint32_t i = 1; i <= (uint32_t)Boot::RatesOff; ++i) CHECK(boot_name((Boot)i)[1] == 'f');
        CHECK(boot_name(Boot::On)[1] == 'n');
    }
    // Stage 5: who owns the second link. Only the engine's target, and only away from its plain 60 Hz.
    {
        using n48dpwant::Link;
        CHECK(!n48e2r::link_owned(true, Link::Boot60) && !n48e2r::link_owned(true, Link::Returned60));
        CHECK(n48e2r::link_owned(true, Link::Busy) && n48e2r::link_owned(true, Link::Live120) && n48e2r::link_owned(true, Link::Live144) && n48e2r::link_owned(true, Link::Live160));
        CHECK(n48e2r::link_owned(true, Link::Lost));      // stopped in an unknown state: still not the table engine's
        CHECK(!n48e2r::link_owned(false, Link::Live160) && !n48e2r::link_owned(false, Link::Busy));      // the 4K as the main display: the second link is its own
    }
    // 10 Dec 2026: the rows again at the larger drawing sizes (only when the second display lists its sizes).
    {
        Gate sz = on; sz.sizes = true;
        N48DispMode4 d{};
        CHECK(!row(on, 3u, &d) && !offered_mode(on, kId160 | (2u << 8)));            // sizes off: the three rows only
        CHECK(offered_mode(on, kId160) && offered_mode(sz, kId160));
        static const uint32_t kWs[3] = { 5120u, 6016u, 6720u }, kHs[3] = { 2880u, 3384u, 3780u };
        for (uint32_t k = 0; k < kRowsMax; ++k) {
            CHECK(row(sz, k, &d));
            const uint32_t step = k / 3u, rate = n48dp2m::rate_of(d.id);
            CHECK(n48dp2m::size_of(d.id) == step && is_engine(rate) && rate == kRows[k % 3u].id && d.flags == N48_DM4_VALID);
            CHECK(d.w == (step ? kWs[step - 1u] : 3840u) && d.h == (step ? kHs[step - 1u] : 2160u) && d.pitchBytes == d.w * 4u);
            CHECK(d.htotal == kRows[k % 3u].htotal && d.vtotal == kRows[k % 3u].vtotal);     // the timing is the plane-size row's
            CHECK(((d.refresh1616 + 0x8000u) >> 16) == hz_of(rate));
            CHECK(offered_mode(sz, d.id));
            // the aux framebuffer's rule for a drawing row: same aspect, larger, at most twice as wide, at most 128 MiB
            if (step) CHECK(d.w <= 7680u && (uint64_t)d.w * 2160u == (uint64_t)d.h * 3840u && (uint64_t)d.pitchBytes * d.h <= (128ull << 20));
        }
        CHECK(!row(sz, kRowsMax, &d));
        CHECK(!offered_mode(sz, kId160 | (4u << 8)) && !offered_mode(sz, 1u | (2u << 8)) && !offered_mode(sz, 1u));   // no smaller size, no table row
        Gate off = sz; off.view = false;
        CHECK(!row(off, 4u, &d) && !offered_mode(off, kId160 | (1u << 8)));
        CHECK(live_at(Link::Live160, 160u) && live_at(Link::Live144, 144u) && live_at(Link::Live120, 120u));
        CHECK(!live_at(Link::Live160, 144u) && !live_at(Link::Busy, 160u) && !live_at(Link::Returned60, 160u));
        CHECK(engine_step(0u) == 0u && engine_step(3u) == 3u && engine_step(4u) == 0u);
        // the id keeps both parts apart
        CHECK(n48dp2m::rate_of(kId144 | (3u << 8)) == kId144 && n48dp2m::size_of(kId144 | (3u << 8)) == 3u);
    }
    std::printf("%s\n", fails ? "FAILED" : "engine rows: ok");
    {   // the monitor's own top rate decides which rows exist (10 Dec 2026)
        uint8_t e[256] = {};
        CHECK(max_hz(nullptr, 256u) == 0u && max_hz(e, 127u) == 0u && max_hz(e, 256u) == 0u);
        uint8_t *d = e + 54u + 18u * 2u; d[3] = 0xFD; d[5] = 48; d[6] = 160;
        CHECK(max_hz(e, 128u) == 160u);
        d[6] = 144; CHECK(max_hz(e, 256u) == 144u);
        d[6] = 5; d[4] = 0x02; CHECK(max_hz(e, 128u) == 260u);       // the +255 offset of EDID 1.4
        d[4] = 0; d[6] = 10; CHECK(max_hz(e, 128u) == 0u);            // not a rate
        d[3] = 0xFC;                                                  // no range descriptor: the CTA block's 3840x2160 120 Hz video code
        e[128] = 0x02; e[130] = 4u + 4u; e[132] = (2u << 5) | 3u; e[133] = 16; e[134] = 97; e[135] = 118;
        CHECK(max_hz(e, 256u) == 120u && max_hz(e, 128u) == 0u);
        e[135] = 117; CHECK(max_hz(e, 256u) == 0u);
        e[132] = (2u << 5) | 31u; CHECK(max_hz(e, 256u) == 0u);       // a block that runs past the collection: not read
        Gate g{ true, true, false, 3840u, 2160u, true };
        CHECK(g.maxHz == 160u && rates(g) == 3u);
        g.maxHz = 144u; CHECK(rates(g) == 2u);
        N48DispMode4 m{};
        CHECK(row(g, 0u, &m) && m.id == kId120 && row(g, 1u, &m) && m.id == kId144);
        CHECK(row(g, 2u, &m) && m.id == n48dp2m::mode_id(kId120, 1u) && m.w == 5120u);       // the next row is the first drawing size, not 160 Hz
        CHECK(row(g, 3u, &m) && m.id == n48dp2m::mode_id(kId144, 1u));
        uint32_t n = 0u; while (row(g, n, &m)) { CHECK(hz_of(n48dp2m::rate_of(m.id)) <= 144u); ++n; }
        CHECK(n == 2u * (1u + n48dp2m::kDrawSteps));
        CHECK(offered_mode(g, kId144) && !offered_mode(g, kId160) && !offered_mode(g, n48dp2m::mode_id(kId160, 1u)) && offered_mode(g, n48dp2m::mode_id(kId120, 2u)));
        g.maxHz = 120u; CHECK(rates(g) == 1u && row(g, 0u, &m) && m.id == kId120 && row(g, 1u, &m) && m.id == n48dp2m::mode_id(kId120, 1u) && !offered_mode(g, kId144));
        g.maxHz = 75u; CHECK(rates(g) == 0u && !row(g, 0u, &m) && !offered_mode(g, kId120));
        g.maxHz = 240u; CHECK(rates(g) == 3u && offered_mode(g, kId160));
        // the switches: on when nothing is set, what they say when set
        CHECK(switch_on(false, 0u) && switch_on(true, 1u) && !switch_on(true, 0u) && !switch_on(true, 2u));
    }
    {   // the cable out and back at a high rate (10 Dec 2026)
        ReplugState s;
        CHECK(replug_tick(s, true, true) == Replug::None && replug_tick(s, true, false) == Replug::None);       // one low sample is a monitor's attention pulse
        CHECK(replug_tick(s, true, true) == Replug::None && !s.out);
        CHECK(replug_tick(s, true, false) == Replug::None && replug_tick(s, true, false) == Replug::Out && s.out);
        for (int i = 0; i < 20; ++i) CHECK(replug_tick(s, true, false) == Replug::None);                        // out: nothing is done
        CHECK(replug_tick(s, true, true) == Replug::None && replug_tick(s, true, true) == Replug::None && replug_tick(s, true, false) == Replug::None);   // a bounce starts the count over
        CHECK(replug_tick(s, true, true) == Replug::None && replug_tick(s, true, true) == Replug::None && replug_tick(s, true, true) == Replug::None);
        CHECK(replug_tick(s, true, true) == Replug::Retrain && !s.out);                                         // once
        CHECK(replug_tick(s, true, true) == Replug::None);
        s = ReplugState{}; s.out = true;
        CHECK(replug_tick(s, false, true) == Replug::None && s.out);                                            // an operation is running: nothing is counted
        // the reconciler: a retrain is a return to 60 Hz although the wanted rate is the live one, then the round
        n48dpwant::Reconciler r;
        n48dpwant::Want w{}; w.active = true; w.milliHz = 160000u; w.changes = 1u; w.changedAtNs = 0ull;
        const uint64_t t = 10000000000ull;
        CHECK(r.decide(w, n48dpwant::Link::Live160, t) == n48dpwant::Act::None);
        r.retrain();
        CHECK(r.retraining() && r.decide(w, n48dpwant::Link::Live160, t) == n48dpwant::Act::Return60);
        r.result(n48dpwant::Act::Return60, 4u, t);                                                              // not ready: asked again after the pause
        CHECK(r.decide(w, n48dpwant::Link::Live160, t) == n48dpwant::Act::None && r.decide(w, n48dpwant::Link::Live160, t + n48dpwant::RetryNs) == n48dpwant::Act::Return60);
        r.result(n48dpwant::Act::Return60, 0u, t);
        CHECK(r.decide(w, n48dpwant::Link::Returned60, t + n48dpwant::RetryNs) == n48dpwant::Act::Round160 && !r.retraining());
        CHECK(r.decide(w, n48dpwant::Link::Live160, t + n48dpwant::RetryNs) == n48dpwant::Act::None);           // live again: no second return
        r.retrain(); r.result(n48dpwant::Act::Return60, 3u, t);
        CHECK(r.ended() && !r.retraining() && r.decide(w, n48dpwant::Link::Live160, t + 2 * n48dpwant::RetryNs) == n48dpwant::Act::None);
    }
    return fails ? 1 : 0;
}
