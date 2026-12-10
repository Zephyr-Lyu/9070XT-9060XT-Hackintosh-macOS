// Option 4, stage 1 (9 Dec 2026): the pipe 0 <-> pipe 1 exchange of the 4K high-rate register plans. Pure: no I/O.
//
// The plans (../dcn41/dcn41_dp1{20,44,60}_modeset_profile.h) run the 4K on pipe 0 with its ODM partner pipe 3; in their "pipe-1 variant"
// the second display is on pipe 1. Exchanging pipes 0 and 1 in every row gives the layout this port is for: the firmware's display
// (the 1080p) stays the main one on pipe 0 and the 4K is the second display on pipe 1 + pipe 3. Pipes 2 and 3 and every global register
// are left as they are.
//
// One row {segment, offset, mask, value} is exchanged in three ways:
//   - its ADDRESS, when it is a register of pipe 0 or 1 (navi48_pipeswap_table.h, generated from the plans' register names);
//   - its VALUE, when a field names an instance (ODM segment sources, MPCC / MPC_OUT selects, DSC forward source, HUBP VTG select,
//     the OTG master update lock select, the ODM memory select);
//   - its MASK and VALUE, when the register is shared and holds one field per instance (the clock block's DTBCLK / gate / pixel-rate
//     divider / DSCCLK / DPPCLK controls, the SYMCLK32 gates).
// The exchange is its own inverse: map(map(row)) == row. Rows the plan skips are decided on the ORIGINAL row, before the exchange.
#pragma once
#include <stdint.h>
#include "navi48_pipeswap_table.h"

namespace n48ps {
enum Kind : uint8_t { None = 0, OdmSrc = 1, Nib0 = 2, Nib4 = 3, LockSel = 4, Mem2 = 5 };
struct Row { uint32_t seg, off, mask, value; };

constexpr uint32_t swap_id(uint32_t id) { return id == 0u ? 1u : id == 1u ? 0u : id; }
// The id in the field at `shift` (width `bits`) exchanged; the rest of the word kept.
constexpr uint32_t swap_field_id(uint32_t v, unsigned shift, unsigned bits) {
    const uint32_t m = ((1u << bits) - 1u) << shift;
    return (v & ~m) | ((swap_id((v & m) >> shift) << shift) & m);
}
// Instance fields 0 and 1 of a packed register exchanged (each `width` bits wide, `stride` apart, starting at `base`).
constexpr uint32_t swap_fields(uint32_t v, unsigned width, unsigned stride, unsigned base) {
    const uint32_t f = (1u << width) - 1u, m0 = f << base, m1 = f << (base + stride);
    const uint32_t a = (v & m0) >> base, b = (v & m1) >> (base + stride);
    return (v & ~(m0 | m1)) | (b << base) | (a << (base + stride));
}
// ODM segment sources: the OPP id of segment i at bits 16 + 4i. Only the segments in use (NUM_OF_INPUT_SEGMENT, bits 1:0, when the
// row covers it) name an OPP: the plan leaves the others 0, and 0 there is not "OPP0".
constexpr uint32_t odm_sources(uint32_t v, uint32_t mask) {
    const unsigned used = (mask & 3u) == 3u ? ((v & 3u) + 1u) : 4u;
    for (unsigned i = 0; i < used && i < 4u; ++i) v = swap_field_id(v, 16u + 4u * i, 4u);
    return v;
}
inline uint32_t value_of(uint8_t kind, uint32_t v, uint32_t mask) {
    switch (kind) {
    case OdmSrc: return odm_sources(v, mask);
    case Nib0: return swap_field_id(v, 0u, 4u);
    case Nib4: return swap_field_id(v, 4u, 4u);
    case LockSel: return swap_field_id(v, 25u, 3u);
    case Mem2: return swap_fields(v, 2u, 2u, 0u);
    default: return v;
    }
}
// The pair holding (seg, off) at either end, or nullptr (a register of pipe 2 / 3 or a global one).
inline const Pair *pair_of(uint32_t seg, uint32_t off) {
    for (unsigned i = 0; i < kPairCount; ++i)
        if (kPairs[i].seg == seg && (kPairs[i].a == off || kPairs[i].b == off)) return &kPairs[i];
    return nullptr;
}
inline bool shared(uint32_t seg, uint32_t off) {
    for (unsigned i = 0; i < kSharedCount; ++i)
        if (kShared[i].seg == seg && kShared[i].off == off) return true;
    return false;
}
// The exchanged row. The pair's kind rewrites only the value (the mask names the same bits on both pipes); a shared register moves
// its mask with its value.
inline Row map(const Row &r) {
    Row o = r;
    if (const Pair *p = pair_of(r.seg, r.off)) {
        o.off = r.off == p->a ? p->b : p->a;
        // Only the bits the row covers carry a meaning: rewrite inside the mask, keep the rest as the plan has it.
        o.value = (r.value & ~r.mask) | (value_of(p->kind, r.value & r.mask, r.mask) & r.mask);
        if (p->kind == Mem2) { o.mask = swap_fields(r.mask, 2u, 2u, 0u); o.value = swap_fields(r.value, 2u, 2u, 0u); }
        return o;
    }
    for (unsigned i = 0; i < kSharedCount; ++i) {
        const Shared &s = kShared[i];
        if (s.seg != r.seg || s.off != r.off) continue;
        o.mask = swap_fields(o.mask, s.width, s.stride, s.base);
        o.value = swap_fields(o.value, s.width, s.stride, s.base);
    }
    return o;
}
// An absolute register (segment base + offset), for the accessors that see addresses only. `bases` = the plans' segment bases
// (index = segment). Returns the exchanged absolute address; a shared register keeps its address (its fields move with map()).
inline uint32_t map_absolute(uint32_t abs, const uint32_t *bases, unsigned nbases) {
    unsigned seg = 0;                                   // the segment whose base is the largest one at or below the address
    for (unsigned s = 1; s < nbases; ++s)
        if (abs >= bases[s] && (seg == 0 || bases[s] > bases[seg])) seg = s;
    if (seg == 0) return abs;
    if (const Pair *p = pair_of(seg, abs - bases[seg])) return bases[seg] + (abs - bases[seg] == p->a ? p->b : p->a);
    return abs;
}
} // namespace n48ps
