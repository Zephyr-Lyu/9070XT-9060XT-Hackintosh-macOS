// Host test of dcn/navi48_dp2_engine_producer_pure.h (option 4, stage 4c).
#include <cstdio>
#include "dcn/navi48_dp2_engine_producer_pure.h"
static int fails = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); ++fails; } } while (0)
using namespace n48eprod;
constexpr uint64_t A = 0x8000000000ull, ALLOC = 507ull * 65536u;

int main() {
    const Plane good{ 3840u, 2160u, 3840u, 8u, 0u, false, 0u, false, 0u, false, false, false, A, A };
    CHECK(surface(good, A, ALLOC) == Why::Ok);
    { Plane p = good; p.fmt = 10u; CHECK(surface(p, A, ALLOC) == Why::Format); }        // a 10-bit plane: the halves would differ (stage 5)
    { Plane p = good; p.dead = true; CHECK(surface(p, A, ALLOC) == Why::Dead); }
    { Plane p = good; p.gated = true; CHECK(surface(p, A, ALLOC) == Why::Gated); }
    { Plane p = good; p.w = 1920u; CHECK(surface(p, A, ALLOC) == Why::Size); }           // already a half: not the 60 Hz plane
    CHECK(surface(good, A, 8323072ull) == Why::Size);                                      // a 1080p allocation cannot hold the 4K frame
    { Plane p = good; p.dcc = true; CHECK(surface(p, A, ALLOC) == Why::Format); }
    { Plane p = good; p.sw = 1u; CHECK(surface(p, A, ALLOC) == Why::Format); }
    { Plane p = good; p.vmid = 1u; CHECK(surface(p, A, ALLOC) == Why::Exact); }
    { Plane p = good; p.vpStart = 1u; CHECK(surface(p, A, ALLOC) == Why::Exact); }
    { Plane p = good; p.cur = A + 0x10000u; CHECK(surface(p, A, ALLOC) == Why::NotA); }  // the take-back did not land on A
    CHECK(surface(good, A + 0x100u, ALLOC) == Why::NotA && surface(good, 0u, ALLOC) == Why::NotA);
    { Plane p = good; p.pending = true; CHECK(surface(p, A, ALLOC) == Why::Pending); }
    { Plane p = good; p.early = A + 0x10000u; CHECK(surface(p, A, ALLOC) == Why::Pending); }

    const Pair ok{ true, { false, false }, { A, A }, { A, A } };
    CHECK(pair_live(ok, A) == Live::Ok);
    CHECK(pair_live(Pair{ false, { false, false }, { A, A }, { A, A } }, A) == Live::Invalid);
    CHECK(pair_live(Pair{ true, { false, true }, { A, A }, { A, A } }, A) == Live::Pending);
    CHECK(pair_live(Pair{ true, { false, false }, { A, A }, { A, A + 0x10000u } }, A) == Live::Pending);   // the right half still fetches the old
    CHECK(pair_live(Pair{ true, { false, false }, { A, A + 0x10000u }, { A, A } }, A) == Live::Wrong);

    CHECK(desc_change_ok(false, false) && !desc_change_ok(true, false) && !desc_change_ok(false, true));

    // ---- the in-kernel producer of instance 1 ----
    struct Env {
        bool takeOk = true, isHeld = false, isAcquired = true, isPaired = false, singleOk = true, retakeOk = true;
        Live live = Live::Pending; unsigned releases = 0, takes = 0;
        bool take_back(uint64_t *x, uint64_t *n) { ++takes; isHeld = true; if (!takeOk) return false; isAcquired = false; *x = A; *n = ALLOC; return true; }
        bool held() const { return isHeld; }
        bool acquired() const { return isAcquired; }
        bool paired(bool on) { if (isAcquired) return false; isPaired = on; return true; }
        void release() { isHeld = false; ++releases; }
        Live pair_live() const { return live; }
        bool single_on(uint64_t x) const { return singleOk && x == A; }
        bool retake() { isHeld = true; if (!retakeOk) return false; isAcquired = false; return true; }
    };
    {
        Env e; Producer<Env> p(e);
        n48dp_msg tok{}, req{}, out{};
        CHECK(!p.owner(0u, &tok));
        CHECK(p.owner(7u, &tok) && tok.generation == 7u && tok.session == kSession && tok.epoch != 0u && p.phase() == Phase::Owned);
        CHECK(!p.drained(tok));
        // A deadline already past: nothing happens (no take-back).
        CHECK(!p.request(tok, 10u, 5u, &req) && e.takes == 0u);
        CHECK(p.request(tok, 10u, 1000u, &req) && req.phase == N48DP_ACKED && n48dp_token(&req, &p.msg()) && p.phase() == Phase::Held);
        CHECK(p.drained(req) && !p.drained(tok));                     // the token after the request is the one that counts
        n48dp_msg acked{};
        CHECK(p.poll(req, &acked) && acked.phase == N48DP_ACKED && n48dp_token(&req, &acked));   // what raise720 checks
        // The snapshot is A itself, only for the 3840x2160 linear surface.
        Range r{}, pool[3]{}; uint64_t img = 0;
        CHECK(!p.snapshot(req, A + 0x10000u, 15360u, 3840u, 2160u, &r, &img));
        CHECK(p.snapshot(req, A, 15360u, 3840u, 2160u, &r, &img) && r.mc == A && r.bytes == ALLOC && img == 15360ull * 2160u);
        CHECK(p.snapshot_healthy(req) && p.pool(req, pool) && pool[2].mc == A && p.phase() == Phase::Pool);
        // The pair not settled yet: no activation, no fault.
        CHECK(!p.pair_ready());
        e.live = Live::Ok;
        CHECK(p.pair_ready() && p.activate(req) && e.isPaired && !e.isHeld && p.phase() == Phase::Active && p.frame_healthy(req));
        // While the pair is live the engine's ownership proof holds without the hold (the bundle presents the paired plane) ...
        e.isAcquired = true;
        CHECK(p.drained(req) && p.snapshot_healthy(req) && p.engine_owned());
        // ... and breaks if something takes the hold again behind the engine's back.
        e.isHeld = true; CHECK(!p.drained(req) && !p.frame_healthy(req)); e.isHeld = false;
        // The bundle acquires the paired plane again; the return takes it back, the 60 Hz restore leaves HUBP1 alone on A.
        e.isAcquired = true;
        CHECK(p.return_begin(req) && p.phase() == Phase::Returning && p.return_owned(req) && p.drained(req) && p.snapshot_healthy(req));
        CHECK(p.return_resume(req) && !e.isPaired && !e.isHeld && p.phase() == Phase::Owned);
        // The next round: a new request from the returned plane.
        e.isAcquired = true; e.live = Live::Pending;
        CHECK(p.owner(7u, &tok) && p.request(tok, 20u, 1000u, &req) && p.phase() == Phase::Held && e.takes == 2u);
        // Resume before any mutation: the single plane goes back to the bundle.
        CHECK(p.resume(req, &out) && out.phase == N48DP_RESUMED && !e.isHeld && p.phase() == Phase::Owned);
    }
    {   // A failed take-back faults the gate for good; the hold is never released by the machine.
        Env e; e.takeOk = false; Producer<Env> p(e);
        n48dp_msg tok{}, req{};
        CHECK(p.owner(3u, &tok) && !p.request(tok, 1u, 100u, &req) && p.phase() == Phase::Faulted && e.isHeld && e.releases == 0u);
        CHECK(!p.owner(3u, &tok) && !p.drained(tok));
    }
    {   // The pair came up wrong: activate faults, the hold stays, the descriptor stays single.
        Env e; Producer<Env> p(e);
        n48dp_msg tok{}, req{}; Range r{}, pool[3]{}; uint64_t img = 0;
        CHECK(p.owner(3u, &tok) && p.request(tok, 1u, 100u, &req) && p.snapshot(req, A, 15360u, 3840u, 2160u, &r, &img) && p.pool(req, pool));
        e.live = Live::Wrong;
        CHECK(!p.activate(req) && p.phase() == Phase::Faulted && e.isHeld && !e.isPaired && e.releases == 0u);
    }
    {   // An abort before the pair: the engine restores 60 Hz, the single plane returns to the bundle.
        Env e; Producer<Env> p(e);
        n48dp_msg tok{}, req{}; Range r{}; uint64_t img = 0;
        CHECK(p.owner(3u, &tok) && p.request(tok, 1u, 100u, &req) && p.snapshot(req, A, 15360u, 3840u, 2160u, &r, &img));
        CHECK(p.abort_owned(req) && p.abort_resume(req) && !e.isHeld && p.phase() == Phase::Owned);
        // A generation change gives a new identity; the old token no longer counts.
        n48dp_msg t2{};
        CHECK(p.owner(4u, &t2) && t2.epoch != tok.epoch && !n48dp_identity(&t2, &tok));
    }
    std::printf("%s\n", fails ? "FAILED" : "engine producer: ok");
    return fails ? 1 : 0;
}
