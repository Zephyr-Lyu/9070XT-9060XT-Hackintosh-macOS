// Role swap, stage 1 (NVRAM navi48-roleswap=1, one boot): the cables are the other way round. Pure: no I/O.
//
// What 9 Dec 2026 showed: the firmware lights the LOWEST connected DisplayPort connector. With the 1080p monitor on connector 1 and the
// reference 4K monitor on connector 2, the 4K became the second display (pipe 1, no DSC, a 600 MHz pipe clock: 60 Hz only) and the
// 1080p the "foreign" main display (amd/n48_role_pure.h). Every engine of the 4K's rates is written for pipe 0.
//
// The swap: in such a boot the driver turns the firmware's pipe 0 off and lights the 4K on pipe 0 itself, through the cold light
// (dcn/navi48_coldlight.inc: Linux's own steps, the path every wake from sleep takes). Stage 1 STOPS after that light and reports;
// what follows on top of it (the 1080p as the second display, the framebuffer driver naming the 4K as the main display) is stage 2.
//
// The cold light has recorded plans for DIG0 and DIG1 only. The plan for DIG2 is the DIG1 plan seen through the connector exchange
// (amd/n48_portswap_pure.h) with p = 2: the same exchange with p = 0 turns the DIG1 plan into the recorded DIG0 plan, step for step
// (tests/roleswap/roleswap_test.cpp). Unlike the exchange's value(), a field is exchanged only when the step's mask covers it: a masked
// step that leaves a field alone must keep leaving it alone.
#ifndef N48_ROLESWAP_PURE_H
#define N48_ROLESWAP_PURE_H
#include <stdint.h>
#include "../amd/n48_portswap_pure.h"
namespace n48swap {
// One plan step's register, mask and value, for an absolute address: the exchange's value rules, applied under the mask.
struct Word { uint32_t addr, mask, value; };
constexpr bool covers(uint32_t mask, uint32_t shift, uint32_t width) { const uint32_t f = ((1u << width) - 1u) << shift; return (mask & f) == f; }
constexpr Word exchange(uint32_t p, uint32_t seg1, uint32_t seg2, uint32_t a, uint32_t mask, uint32_t v) {
    using namespace n48port;
    Word w{ addr(p, seg1, seg2, a), mask, v };
    if (!active(p)) return w;
    if (a >= seg2) {
        const uint32_t o = a - seg2;
        if (o >= kDigBeCntl0 && (o - kDigBeCntl0) % kEncStride == 0u && pair((o - kDigBeCntl0) / kEncStride, p)) {
            w.mask = swap_bits(mask, 8u + kHome, 8u + p); w.value = swap_bits(v, 8u + kHome, 8u + p);      // DIG_FE_SOURCE_SELECT: a bit per front end
            if (covers(mask, 28u, 3u)) w.value = swap_field(w.value, 28u, 3u, p);                          // DIG_HPD_SELECT
            return w;
        }
        if (o >= kMapper0 && pair(o - kMapper0, p)) { if (covers(mask, 0u, 3u)) w.value = swap_field(v, 0u, 3u, p); return w; }
        if (o >= kAuxControl0 && (o - kAuxControl0) % kAuxStride == 0u && pair((o - kAuxControl0) / kAuxStride, p)) { if (covers(mask, 20u, 3u)) w.value = swap_field(v, 20u, 3u, p); return w; }
        if (o == kAuxCtrl5) { w.mask = swap_bits(mask, 12u + kHome, 12u + p); w.value = swap_bits(v, 12u + kHome, 12u + p); return w; }
        if (o == kHpdY) { w.mask = swap_bytes(mask, kHome, p); w.value = swap_bytes(v, kHome, p); return w; }
    }
    if (a >= seg1 && a - seg1 >= kSymclkA && pair(a - seg1 - kSymclkA, p) && (v & 0x10u) && covers(mask, 8u, 3u)) w.value = swap_field(v, 8u, 3u, p);
    return w;
}
// A recorded step {op, seg, off, mask, value} of the DIG1 plan moved to connector p. Steps without a register (seg 0) and the register-copy
// op of the init list ('C', its arg is a dword of the same segment) are not exchanged; the plan has no 'C' that names an encoder register.
template <class Step> inline Step move_step(const Step &e, uint32_t p, uint32_t seg1, uint32_t seg2) {
    Step o = e;
    if (e.seg != 1u && e.seg != 2u) return o;
    const uint32_t base = e.seg == 1u ? seg1 : seg2, a = base + e.off;
    const Word w = exchange(p, seg1, seg2, a, e.mask, e.value);
    o.off = (uint16_t)(w.addr - base); o.mask = w.mask; o.value = w.value;
    return o;
}

// ---- the decision, from reads only (before anything is written) ----------------------------------------------------------------
// litConn = the DisplayPort connector the firmware lit (the exchange's discover()); litForeign = its EDID is not the qualified raster;
// typed[i] = connector i's EDID (as RDNA4FB read it) names the qualified raster as its preferred timing; sensed[i] = its hot-plug pin is high.
enum class Why : uint32_t { Go = 0, NotArmed = 1, LitQualified = 2, NoQualified = 3, TwoQualified = 4, Irregular = 5, NoNative = 6, HdmiMain = 7, LitUnknown = 8, Same = 9 };
struct Decision { Why why; uint32_t from, to; };
constexpr Decision decide(bool armed, bool nativeOn, bool hdmiMain, bool irregular, uint32_t litConn, bool litForeign, const bool typed[3], const bool sensed[3]) {
    if (!armed) return { Why::NotArmed, litConn, litConn };
    if (!nativeOn) return { Why::NoNative, litConn, litConn };
    if (hdmiMain) return { Why::HdmiMain, litConn, litConn };
    if (irregular) return { Why::Irregular, litConn, litConn };
    if (litConn >= n48port::kDpConnectors) return { Why::LitUnknown, litConn, litConn };
    if (!litForeign) return { Why::LitQualified, litConn, litConn };
    uint32_t to = 0xffu, n = 0u;
    for (uint32_t i = 0; i < n48port::kDpConnectors; ++i) if (i != litConn && typed[i] && sensed[i]) { to = i; ++n; }
    if (n == 0u) return { Why::NoQualified, litConn, litConn };
    if (n > 1u) return { Why::TwoQualified, litConn, litConn };
    if (to == litConn) return { Why::Same, litConn, litConn };
    return { Why::Go, litConn, to };
}
// The cold light's idle pipes (navi48_coldlight.inc idleRestore): the word to leave in HUBP<1..3>_DCHUBP_CNTL, from the word read.
// The power gating resets HUBP_TTU_DISABLE (bit 12) to 1 there. The role swap's own run (swapRun) clears it, as the firmware leaves
// it: the second display then takes such a pipe over the plan's hub words (TTU off: ODM underflow, the 9 Dec 2026 swap boot).
// Every other run of the cold light is a wake from sleep and KEEPS the bit: 0.1.159 cleared it there too, the second display was relit
// with TTU on and the power firmware did not answer the first clock floor after the wake (no desktop, 10 Dec 2026).
constexpr uint32_t kHubpTtuDisable = 0x1000u;
constexpr uint32_t idle_hubp_cntl(bool swapRun, uint32_t read) { return (swapRun && read != 0xffffffffu) ? (read & ~kHubpTtuDisable) : read; }
constexpr const char *why_name(Why w) {
    return w == Why::Go ? "the 4K is lit as the main display" : w == Why::NotArmed ? "not armed" : w == Why::LitQualified ? "the firmware lit the qualified display (nothing to swap)" :
           w == Why::NoQualified ? "no other connector carries the qualified display" : w == Why::TwoQualified ? "two other connectors carry a qualified display" :
           w == Why::Irregular ? "this board's AUX lines differ from its transmitters" : w == Why::NoNative ? "the native boot is off" :
           w == Why::HdmiMain ? "the firmware lit an HDMI display" : w == Why::LitUnknown ? "the connector the firmware lit is unknown" : "the same connector";
}
}   // namespace n48swap
#endif
