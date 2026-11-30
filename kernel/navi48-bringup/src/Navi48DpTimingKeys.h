#pragma once
// roadmap-4k160 795 (PLAN_MACOS160.md, plan B experiment), selector 33.
// macOS drives the DP desktop on a 30 Hz clock (CVDisplayLink nominal 33 333 333 ns) at 60 Hz and at 160 Hz alike. IOGraphics
// publishes IOFBCurrentPixelClock / IOFBCurrentPixelCount on the framebuffer only when the driver's getTimingInfoForDisplayMode
// returns a detailed timing; RDNA4FB does not implement it, so the two properties are absent. This selector writes (or removes)
// exactly those IORegistry properties on the RDNA4FB service, from the LIVE main raster:
//   IOFBCurrentPixelClock     = the pixel clock in Hz (the EDID row / DP_DTO0 / the private pair clock, as the vblank sampler reads it)
//   IOFBCurrentPixelCount     = hTotal * vTotal of the lit OTG (and IOFBCurrentPixelCountReal, as IOGraphics sets both)
// op 0: report only (reads the raster and the current properties). op 1 + magic: set. op 2 + magic: remove.
// 797: op 3 + magic switches the DP vblank-clock fix ON, op 4 + magic OFF (797: off at every boot; 798: on at boot unless boot-arg navi48-dpvbl=0 or safe boot). With it on, the DP vblank sampler
// takes the pixel clock from DP_DTO0 when no EDID row matches (the 4K60 boot raster) and accepts the 4K160 paired raster, so
// vblank stamps are written for the DP display; nothing else changes. Register READS only.
// Register READS only; no register write, no SMU/DAL message, no scanout or mode change. Root only (user client policy).
#include <stdint.h>
#define NAVI48_DP_TIMING_KEYS_MAGIC 0x4e3438544d4b4559ull   /* "N48TMKEY" */
struct Navi48DpTimingKeysReport {
 uint32_t version, size, op, rc;        // rc 0 ok, 1 args, 2 no device / raster not readable, 3 RDNA4FB not found (fbCount), 4 values refused, 5 property write failed
 uint32_t fbCount, otg, hTot, vTot;
 uint64_t pixHz, pixelCount, periodNs;  // what the live raster gives (0 when not readable)
 uint64_t beforeClock, beforeCount, afterClock, afterCount;
 uint32_t beforePresent, afterPresent;  // bit 0 IOFBCurrentPixelClock, bit 1 IOFBCurrentPixelCount, bit 2 (797) DP vblank-clock fix is on
};
static_assert(sizeof(Navi48DpTimingKeysReport) == 96, "dp timing keys report ABI");
#ifdef __cplusplus
namespace n48timingkeys {
// A raster is published only when it is a plausible display timing: 20 .. 400 Hz, 25 MHz .. 3 GHz, totals of a real mode.
constexpr bool acceptable(uint32_t hTot, uint32_t vTot, uint64_t pixHz) {
    if (hTot < 640u || hTot > 16384u || vTot < 480u || vTot > 8192u) return false;
    if (pixHz < 25000000ull || pixHz > 3000000000ull) return false;
    const uint64_t count = uint64_t(hTot) * vTot;
    return pixHz >= count * 20ull && pixHz <= count * 400ull;
}
constexpr uint64_t pixel_count(uint32_t hTot, uint32_t vTot) { return uint64_t(hTot) * vTot; }
// roadmap-4k160 796: OTG0's pixel clock from its DP DTO (DCCG, BASE_IDX 1): OTG0_PIXEL_RATE_CNTL (DP_DTO0_ENABLE, bit 4),
// OTG_PIXEL_RATE_DIV (the DTO's integer part for OTG0, bits 4:1), DP_DTO0_PHASE and DP_DTO0_MODULO (Hz, DPREFCLK).
//   pixel clock = integer * modulo + phase
// Live values: 4K60 boot 0x11090 / 0x8421 / 533 250 000 / 720 000 000 -> 533.25 MHz; 4K160 0x1090 / 0x8423 / 684 370 000 /
// 720 000 000 -> 1404.37 MHz. 0 = not readable as a DTO clock (disabled, a dead read, or values outside a DTO's range).
constexpr uint64_t dto_pixel_hz(uint32_t ctl, uint32_t div, uint32_t phase, uint32_t modulo) {
    if (ctl == 0xffffffffu || div == 0xffffffffu || phase == 0xffffffffu || modulo == 0xffffffffu) return 0ull;
    if ((ctl & 0x10u) == 0u) return 0ull;
    if (modulo < 100000000u || modulo > 2000000000u || phase >= modulo) return 0ull;
    const uint64_t integer = (div >> 1) & 0xfu;
    if (integer > 4u) return 0ull;
    return integer * modulo + phase;
}
// roadmap-4k160 798: the boot default of the DP vblank-clock fix: on, unless the boot-arg navi48-dpvbl is present with value 0
// or the machine is in safe boot (-x). Any other value of the boot-arg leaves it on.
inline bool fix_default(bool argPresent, uint32_t argValue, bool safeBoot) { return !safeBoot && !(argPresent && argValue == 0u); }
// roadmap-4k160 797: the DP_DTO0 remainder (phase, Hz) of the two private paired rasters, both with integer part 1 and a
// 720 MHz modulo: 4K120 CTA (4400 x 2250, 1188 MHz) and 4K160 DSC (3936 x 2230, 1404.37 MHz). 0 = not a paired raster we drive.
constexpr uint32_t pair_phase(uint32_t hTot, uint32_t vTot) {
    // 835 (A3): the 4K120 DSC pair raster (4000 x 2287, 1097.75 MHz): 1097750000 - 720000000.
    return (hTot == 4400u && vTot == 2250u) ? 468000000u : (hTot == 3936u && vTot == 2230u) ? 684370000u :
           (hTot == 4000u && vTot == 2287u) ? 377750000u :
           (hTot == 4000u && vTot == 2220u) ? 557400000u : 0u;   // 837 (A4): 4K144 DSC pair raster (1277.4 MHz)
}
}
#endif
