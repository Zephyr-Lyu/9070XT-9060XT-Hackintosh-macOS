// Option 4, stage 4c: the 160 Hz engine's PRODUCER when it serves the SECOND display (the 4K on OTG1 / HUBP1 + HUBP3).
//
// The main display's producer is a whole protocol (the N1C pause, an SDMA snapshot, three private frames the Metal bundle renders into,
// RDNA4FB's writers). The second display needs none of it: the second display's own rate engine (navi48_dp2_rate.inc) already changes
// its plane under macOS with the 919 take-back:
//   pause   = scanXRevoke(1): the plane goes back to buffer A (the instance's kernel-owned console, HELD for the boot) and every Present of
//             the bundle answers REVOKED until it acquires again;
//   round   = the engine scans A (one surface, both halves: the right half's viewport starts at 1920);
//   resume  = once both halves scan A settled, instance 1's descriptor becomes the PAIRED one (n48scanx::desc_paired, HUBP1 + HUBP3 under
//             OTG1's group lock) and the bundle acquires again: the same 3840x2160 plane to it, its geometry never changed.
// Pure judgements of those three steps; host test tests/pipeswap/engine_producer_test.cpp.
#pragma once
#include <stdint.h>

namespace n48eprod {

constexpr uint32_t kW = 3840u, kH = 2160u;

// HUBP1's plane after the take-back, read before the engine's mutation mark.
struct Plane {
    uint32_t w, h, pitchPx, fmt, sw; bool dcc;         // the surface (w / h = HUBP1's viewport: the whole plane at 60 Hz, one pipe)
    uint32_t vmid; bool tmz; uint32_t vpStart;          // what makes A a plain physical surface
    bool gated, pending, dead;
    uint64_t cur, early;                                 // the programmed address and EARLIEST_INUSE
};
enum class Why : uint32_t { Ok = 0, Dead, Gated, Size, Format, Exact, NotA, Pending };
// The surface the engine may scan: buffer A, 3840x2160, linear, 8 bit, nothing pending, fetched as programmed.
// Stage 5: 8 bit ONLY. The pair profiles write the right half's (HUBP3) format as 8 bit and the second display's present never writes a
// format, so a 10-bit plane would leave the two halves in different formats: refused before anything is changed (HDR off on the 4K first).
// `allocBytes` = A's allocation: it must hold the frame.
constexpr Why surface(const Plane &p, uint64_t a, uint64_t allocBytes) {
    return p.dead ? Why::Dead : p.gated ? Why::Gated
         : (p.w != kW || p.h != kH || p.pitchPx != kW || allocBytes < (uint64_t)kW * 4u * kH) ? Why::Size
         : (p.fmt != 8u || p.sw != 0u || p.dcc) ? Why::Format
         : (p.vmid != 0u || p.tmz || p.vpStart != 0u) ? Why::Exact
         : (a == 0u || (a & 0xFFFFull) != 0u || p.cur != a) ? Why::NotA
         : (p.pending || p.early != a) ? Why::Pending : Why::Ok;
}

// The pair after the engine's modeset (dcn41_pair_sample over OTG1 / HUBP1 / HUBP3): both halves on A, settled.
struct Pair { bool valid, pending[2]; uint64_t current[2], earliest[2]; };
enum class Live : uint32_t { Ok = 0, Invalid, Pending, Wrong };
constexpr Live pair_live(const Pair &s, uint64_t a) {
    return !s.valid ? Live::Invalid
         : (s.current[0] != a || s.current[1] != a) ? Live::Wrong
         : (s.pending[0] || s.pending[1] || s.earliest[0] != a || s.earliest[1] != a) ? Live::Pending : Live::Ok;
}

// Instance 1 may change its descriptor (single <-> paired) only while the bundle does not hold it: not acquired, nothing restoring.
constexpr bool desc_change_ok(bool acquired, bool restoring) { return !acquired && !restoring; }

}  // namespace n48eprod

// ---- 4c second half: the in-kernel PRODUCER of instance 1 -------------------------------------------------------------------------------------------------
// The engine talks to its producer through the N1C calls (amdgpu::n1c_dp_*). With the second display as the target (dpprod, the shim in
// navi48_dp_prod_shim.inc) those calls reach this machine instead. It speaks the same protocol (Navi48DpPause.h: a gate with an owner
// token, REQUESTED -> ACKED -> RESUMED) but there is no bundle to ask: the kernel takes instance 1 back itself and ACKs at once.
//   owner          a token for generation `gen` (a new identity when the generation changed)
//   request        REQUESTED, the take-back (E::take_back: the hold + the 919 revoke + the surface judgement), ACKED
//   drained        ACKED, no fault, the plane held and not acquired by the bundle
//   resume         before any mutation: RESUMED, the hold released (the bundle takes the single plane again)
//   snapshot/pool  A itself (no copy, no private frames): the engine scans A in both halves
//   activate       both halves scan A settled (E::pair_live), the descriptor PAIRED, the hold released: the bundle presents again (paired)
//   return_begin   the hold and the take-back of the paired plane (A in both halves); return_owned while it is held
//   return_resume  after the engine's 60 Hz restore: HUBP1 alone on A (E::single_on), the descriptor single, the hold released
// Any failure FAULTS the gate (n48dp_gate_fault): every later call refuses and the hold is never released by this machine (the plane stays
// on A, which the kernel owns: a frozen picture, never a torn or foreign one).
#include "../Navi48DpPause.h"
namespace n48eprod {
enum class Phase : uint32_t { Idle = 0, Owned, Held, Snapshot, Pool, Active, Returning, Faulted };
struct Range { uint64_t mc, bytes; };
constexpr uint64_t kSession = 0x4E3402ull;        // the identity of the in-kernel producer ("N4", instance 2 of the protocol's sessions)
template <class E> class Producer {
    E &e;
    n48dp_gate g{};
    Phase ph = Phase::Idle;
    uint64_t epoch = 0, a = 0, alloc = 0;
    bool same(const n48dp_msg &t) const { return g.attached && n48dp_token(&g.m, &t) && !g.m.fault && ph != Phase::Faulted; }
    bool fail(uint32_t why) { n48dp_gate_fault(&g, why); ph = Phase::Faulted; return false; }
public:
    explicit Producer(E &env) : e(env) {}
    Phase phase() const { return ph; }
    uint64_t surface() const { return a; }
    uint64_t allocation() const { return alloc; }
    const n48dp_msg &msg() const { return g.m; }
    bool owner(uint32_t gen, n48dp_msg *tok) {
        if (!tok || gen == 0u || ph == Phase::Faulted) return false;
        if (ph == Phase::Held || ph == Phase::Snapshot || ph == Phase::Pool || ph == Phase::Returning) return false;   // a transaction is open
        if (!g.attached || g.m.generation != gen) {
            n48dp_gate fresh{};
            if (!n48dp_gate_attach(&fresh, ++epoch, kSession, gen)) return false;
            g = fresh;
            if (ph == Phase::Idle) ph = Phase::Owned;
        }
        *tok = g.m;
        return true;
    }
    bool request(const n48dp_msg &owner, uint64_t now, uint64_t deadline, n48dp_msg *out) {
        if (!out || (ph != Phase::Owned && ph != Phase::Active) || !n48dp_gate_request(&g, &owner, now, deadline, 0)) return false;
        if (ph == Phase::Active) return fail(N48DP_F_PROTOCOL);       // a round starts from a returned plane (return_resume), never from a live pair
        uint64_t A = 0, n = 0;
        if (!e.take_back(&A, &n)) return fail(N48DP_F_GPU_UNKNOWN);
        a = A; alloc = n; g.m.phase = N48DP_ACKED; ph = Phase::Held;
        *out = g.m;
        return true;
    }
    bool poll(const n48dp_msg &t, n48dp_msg *out) { if (!out || !g.attached || !n48dp_identity(&g.m, &t)) return false; *out = g.m; return true; }
    void fault(uint32_t why) { (void)fail(why ? why : N48DP_F_PROTOCOL); }
    // The engine's ownership proof (DpLinkTest::owned, every transport step): the plane is the engine's. Before the pair and during the
    // return that means HELD and not acquired; while the pair is LIVE the bundle presents through the paired descriptor (no hold), and the
    // main display's producer stays "drained" in that state too (its pause stays ACKED for the whole live time).
    bool engine_owned() const {
        return ph == Phase::Active ? !e.held()
             : (ph == Phase::Held || ph == Phase::Snapshot || ph == Phase::Pool || ph == Phase::Returning) && e.held() && !e.acquired();
    }
    bool drained(const n48dp_msg &t) const { return same(t) && engine_owned(); }
    bool resume(const n48dp_msg &t, n48dp_msg *out) {      // before the engine wrote anything: the single plane goes back to the bundle
        if (!out || !same(t) || ph != Phase::Held || !n48dp_gate_resume(&g, &t)) return false;
        e.release(); ph = Phase::Owned; *out = g.m;
        return true;
    }
    bool snapshot(const n48dp_msg &t, uint64_t src, uint32_t pitch, uint32_t w, uint32_t h, Range *r, uint64_t *imageBytes) {
        if (!r || !imageBytes || !drained(t) || ph != Phase::Held || src != a || pitch != kW * 4u || w != kW || h != kH) return false;
        *r = Range{ a, alloc }; *imageBytes = (uint64_t)pitch * h; ph = Phase::Snapshot;
        return true;
    }
    bool snapshot_healthy(const n48dp_msg &t) const { return same(t) && ph != Phase::Held && engine_owned(); }
    bool pool(const n48dp_msg &t, Range r[3]) {
        if (!r || !snapshot_healthy(t) || ph != Phase::Snapshot) return false;
        for (unsigned i = 0; i < 3u; ++i) r[i] = Range{ a, alloc };
        ph = Phase::Pool;
        return true;
    }
    bool pair_ready() const { return ph == Phase::Pool && e.pair_live() == Live::Ok; }
    bool activate(const n48dp_msg &t) {
        if (!snapshot_healthy(t) || ph != Phase::Pool) return false;
        if (e.pair_live() != Live::Ok) return fail(N48DP_F_GPU_UNKNOWN);
        if (!e.paired(true)) return fail(N48DP_F_PROTOCOL);
        g.m.phase = N48DP_RESUMED; e.release(); ph = Phase::Active;
        return true;
    }
    bool frame_healthy(const n48dp_msg &t) const { return same(t) && ph == Phase::Active && !e.held(); }
    bool return_begin(const n48dp_msg &t) {
        if (!same(t) || ph != Phase::Active) return false;
        if (!e.retake()) return fail(N48DP_F_GPU_UNKNOWN);
        g.m.phase = N48DP_ACKED; ph = Phase::Returning;
        return true;
    }
    bool return_owned(const n48dp_msg &t) const { return same(t) && ph == Phase::Returning && e.held() && !e.acquired(); }
    bool return_resume(const n48dp_msg &t) {
        if (!return_owned(t)) return false;
        if (!e.single_on(a)) return fail(N48DP_F_GPU_UNKNOWN);
        if (!e.paired(false)) return fail(N48DP_F_PROTOCOL);
        g.m.phase = N48DP_RESUMED; e.release(); ph = Phase::Owned;
        return true;
    }
    // The abort of a forward transaction (the engine restores 60 Hz itself): owned while held; resume = the single plane on A again.
    bool abort_owned(const n48dp_msg &t) const { return same(t) && (ph == Phase::Held || ph == Phase::Snapshot || ph == Phase::Pool) && e.held() && !e.acquired(); }
    bool abort_resume(const n48dp_msg &t) {
        if (!abort_owned(t)) return false;
        if (!e.single_on(a)) return fail(N48DP_F_GPU_UNKNOWN);
        g.m.phase = N48DP_RESUMED; e.release(); ph = Phase::Owned;
        return true;
    }
};
}  // namespace n48eprod
