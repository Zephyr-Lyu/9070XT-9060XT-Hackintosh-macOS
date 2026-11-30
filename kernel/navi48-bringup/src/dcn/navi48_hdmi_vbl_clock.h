#pragma once
// roadmap-4k160 794: the pixel clock behind an HDMI display's vblank stamps.
// The stamp period is hTot * vTot / pixel clock. The totals are read from the live OTG, but the clock came from the fixed
// per-display geometry table (the 60 Hz boot mode, 148.5 MHz). After the display was moved to a high-refresh plan the totals
// changed and the table clock did not: 1080p165 totals (2080 x 1136) over 148.5 MHz gave 15 911 649 ns (62.847 Hz), and that
// is the frame clock macOS then used for the display (measured 10 Nov 2026, macos160/OLCUM_TABAN_60.txt).
// Here: when the live raster is exactly one of the generated mode plans, that plan's pixel clock; otherwise the table clock,
// unchanged. Pure, host-testable. No I/O.
#include <stdint.h>
#include "navi48_hdmi_mode_plans.h"
namespace n48vblclock {
constexpr uint64_t pix_hz_for_raster(uint32_t w, uint32_t h, uint32_t hTot, uint32_t vTot, uint64_t tableHz) {
    for (const n48modeplans::Plan &p : n48modeplans::kPlans)
        if (p.hactive == w && p.vactive == h && p.htotal == hTot && p.vtotal == vTot) return uint64_t(p.pix_khz) * 1000ull;
    return tableHz;
}
}
