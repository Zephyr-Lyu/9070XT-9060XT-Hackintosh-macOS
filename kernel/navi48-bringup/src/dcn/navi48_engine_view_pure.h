// Option 4, stage 2 (9 Dec 2026): the 4K high-rate engine's own view of the card. Pure: no I/O.
//
// The engine (the 120/144/160 Hz rounds: register plans, link stop / source / stream, AUX) was written for ONE layout: the 4K on
// connector 1 (PHY B / DIG1 / DP1 / AUX1 / HPD 2) driven by pipe 0 (OTG0 + ODM partner pipe 3). Two exchanges, each its own inverse,
// let it drive the 4K where it really is without changing a line of it:
//   - the connector exchange 1 <-> p (amd/n48_portswap_pure.h, the "virtual port" the main display already uses), and
//   - the pipe exchange 0 <-> 1 (navi48_pipeswap_pure.h, stage 1).
// Unlike gPortSwap, which sits in the driver-wide accessor and moves the MAIN display, this view is applied only to the engine's own
// accesses (DpTransport::readAbs / writeAbs): the firmware's display on pipe 0 / connector 1 and every other driver path keep the real
// card. The two exchanges touch disjoint address sets; one value crosses them: the engine's DIG1 front end names its source OTG
// (DIG_FE_CNTL.DIG_SOURCE_SELECT, "OTG0 only" in the stream code) and must name OTG1. Off (on == false): the identity.
//
// Addresses are absolute dwords in the ENGINE's frame; `seg` = this card's segment bases (index = the plans' segment number).
#pragma once
#include <stdint.h>
#include "n48_portswap_pure.h"
#include "navi48_pipeswap_pure.h"

namespace n48view {
constexpr uint32_t kDigFeCntl1 = 0x21b7u;        // DIG1_DIG_FE_CNTL (dcn41_dp_stream_profile.h), segment 2
constexpr uint32_t kDigSourceMask = 0x7u;        // DIG_SOURCE_SELECT 2:0 = the OTG that feeds this front end

struct View {
    bool on;                 // false: every function is the identity
    bool pipes;              // the pipe exchange 0 <-> 1 (the 4K on pipe 1)
    uint32_t port, aux;      // the connector exchange 1 <-> port; aux = the AUX line serving it (n48port: == port on a regular board)
    uint32_t seg[4];         // segment bases: [1] DCCG, [2] DCN, [3] MPC
};

// The plans' segment and offset of an absolute address (the largest base at or below it), 0 = none.
inline uint32_t seg_of(const View &v, uint32_t a) {
    uint32_t s = 0;
    for (uint32_t i = 1; i < 4u; ++i)
        if (v.seg[i] && a >= v.seg[i] && (s == 0 || v.seg[i] > v.seg[s])) s = i;
    return s;
}
// The pipe exchange of one whole register word at engine address `a` (value rewrite only; the address is separate).
inline uint32_t pipe_word(const View &v, uint32_t a, uint32_t w) {
    if (!v.pipes || w == 0xffffffffu) return w;
    const uint32_t s = seg_of(v, a);
    if (s == 2u && a - v.seg[2] == kDigFeCntl1)
        return (w & ~kDigSourceMask) | (n48ps::swap_id(w & kDigSourceMask) & kDigSourceMask);
    if (s == 0u) return w;
    return n48ps::map(n48ps::Row{s, a - v.seg[s], 0xffffffffu, w}).value;
}
inline uint32_t pipe_addr(const View &v, uint32_t a) { return v.pipes ? n48ps::map_absolute(a, v.seg, 4u) : a; }
inline bool ports(const View &v) { return n48port::active2(v.port, v.aux); }

// Engine address -> the hardware address.
// A mask of pipes (bit n = pipe n) and a per-pipe table, from the engine's frame to the hardware's: pipes 0 and 1 change places.
// (The shared clock plan is the hardware's: its owner / main masks and its per-pipe clock requirements.) Its own inverse.
constexpr uint32_t pipe_mask(const View &v, uint32_t m) {
    return (v.on && v.pipes) ? ((m & ~3u) | ((m & 1u) << 1) | ((m >> 1) & 1u)) : m;
}
template <class T> inline void pipe_table(const View &v, T t[4]) { if (v.on && v.pipes) { const T x = t[0]; t[0] = t[1]; t[1] = x; } }

inline uint32_t hw_addr(const View &v, uint32_t a) {
    if (!v.on) return a;
    const uint32_t p = pipe_addr(v, a);
    return ports(v) ? n48port::addr(v.port, v.aux, v.seg[1], v.seg[2], p) : p;
}
// A word the engine writes at engine address `a` -> the word the hardware gets.
inline uint32_t hw_word(const View &v, uint32_t a, uint32_t w) {
    if (!v.on) return w;
    const uint32_t p = pipe_addr(v, a);
    const uint32_t x = pipe_word(v, a, w);
    return ports(v) ? n48port::value(v.port, v.aux, v.seg[1], v.seg[2], p, x) : x;
}
// A word read from the hardware for engine address `a` -> the word the engine expects (the same exchanges, the other way round).
inline uint32_t engine_word(const View &v, uint32_t a, uint32_t w) {
    if (!v.on) return w;
    const uint32_t p = pipe_addr(v, a);
    const uint32_t x = ports(v) ? n48port::value(v.port, v.aux, v.seg[1], v.seg[2], p, w) : w;
    return pipe_word(v, a, x);
}
// The view for the 4K as the second display: pipe 1, connector `port`, AUX line `aux`.
inline View second_display(uint32_t port, uint32_t aux, uint32_t seg1, uint32_t seg2, uint32_t seg3) {
    return View{true, true, port, aux, {0u, seg1, seg2, seg3}};
}
} // namespace n48view
