// 0.1.111 (HDMI rates on the RX 9060 XT, step 3): the HDMI row ADOPTS the display that the HdmiC boot path lit on UNIPHY_C (instance 1: OTG1 /
// DIG2 / PHY C, firmware templates 3 / 5 / 7, the typed CEA 1920x1080@60 in DVI). Pure. No I/O.
// What adoption is: the engine's state says "the slot's HDMI row is live on route C at mode 1" (no register is written: the picture is the one
// the boot path made), the mode table is built from THIS monitor's EDID over DDC2, and the display nub hands macOS that table (gDp2Ops4) instead
// of the one-mode table. A rate change then runs the HDMI row's proven TMDS modeset (navi48_dp2_hdmi.inc run_hdmi_rate) on route C.
// What it does NOT do: change the plane's size (the boot path's buffers hold one 1080p frame: only 1920x1080 rows), retrain anything, watch
// hot-plug (the boot path never did either). Trial switch NVRAM navi48-n44hdmirates=1; absent = the HdmiC path exactly as before.
// The display model needs the MAIN display as pipe 0 really scans it: its raster from OTG0's registers (the fields the rate engine owns) and
// its frame rate measured; this file turns those into a timing.
#ifndef N48_DP2_HDMIC_PURE_H
#define N48_DP2_HDMIC_PURE_H
#include <stdint.h>
#include "navi48_dp2_rate_pure.h"
#include "navi48_hdmic_why.h"
namespace n48hdmic {
// The raster fields of an image (n48dp2r::image_matches writes them; this is its inverse): 24 H_TOTAL-1, 25 V_TOTAL-1, 29 HSYNC width,
// 31 VSYNC width, 32 HBLANK end (H_TOTAL - front porch), 33 HBLANK start - ..., 34 / 35 the vertical twins. milliHz = the measured frame rate.
// The pixel clock is H_TOTAL x V_TOTAL x rate, rounded to 10 kHz (an EDID's step). false = fields that are not a progressive raster.
inline bool timing_from_image(const n48dp2r::Image &v, uint32_t milliHz, Edid::DetailedTiming &t) {
    if (!v.valid) return false;
    auto f = [&](unsigned i) { return v.bits[i] >> n48dp2r::field(i).shift; };
    const uint32_t ht = f(24) + 1u, vt = f(25) + 1u, hsw = f(29), vsw = f(31), hbe = f(32), hbs = f(33), vbe = f(34), vbs = f(35);
    if (ht < 640u || ht > 16384u || vt < 480u || vt > 16384u || hbe > ht || vbe > vt || hbs >= hbe || vbs >= vbe || hsw == 0u || vsw == 0u) return false;
    const uint32_t hfp = ht - hbe, vfp = vt - vbe, ha = hbe - hbs, va = vbe - vbs;
    if (ha < 640u || va < 480u || ha >= ht || va >= vt || hfp + hsw >= ht - ha || vfp + vsw >= vt - va) return false;
    if (milliHz < 23000u || milliHz > 500000u) return false;
    const uint64_t khz = ((uint64_t)ht * vt * milliHz / 1000000ull + 5ull) / 10ull * 10ull;
    if (khz == 0u || khz > 2000000ull) return false;
    t = Edid::DetailedTiming{};
    t.pixelClockKHz = (uint32_t)khz; t.hActive = (uint16_t)ha; t.hBlank = (uint16_t)(ht - ha); t.hSyncOffset = (uint16_t)hfp; t.hSyncWidth = (uint16_t)hsw;
    t.vActive = (uint16_t)va; t.vBlank = (uint16_t)(vt - va); t.vSyncOffset = (uint16_t)vfp; t.vSyncWidth = (uint16_t)vsw;
    t.hSyncPositive = t.vSyncPositive = true; t.interlaced = false;
    return true;
}
// The boot path's raster IS the table's mode 1: the typed CEA 1920x1080@60 (n48dp2r::kBootTiming, what disp2 timing of instance 1 programs).
// Adoption only takes a pipe that scans exactly it (totals and active size from OTG1's fields) at a rate within 1 % of 60 Hz.
inline bool boot_raster(const n48dp2r::Image &v, uint32_t milliHz) {
    Edid::DetailedTiming t{};
    if (!timing_from_image(v, 59000u, t)) return false;
    const Edid::DetailedTiming &b = n48dp2r::kBootTiming;
    return t.hActive == b.hActive && t.vActive == b.vActive && t.hTotal() == b.hTotal() && t.vTotal() == b.vTotal() && t.hSyncOffset == b.hSyncOffset &&
           t.hSyncWidth == b.hSyncWidth && t.vSyncOffset == b.vSyncOffset && t.vSyncWidth == b.vSyncWidth && milliHz >= 59400u && milliHz <= 60600u;
}
}
#endif
