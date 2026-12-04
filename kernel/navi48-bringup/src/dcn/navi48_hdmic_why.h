// 0.1.111: the HdmiC adoption's switch and answers (navi48_dp2_hdmic_pure.h), small enough for Navi48Bringup.cpp. Pure.
#ifndef N48_HDMIC_WHY_H
#define N48_HDMIC_WHY_H
#include <stdint.h>
namespace n48hdmic {
constexpr uint32_t kSwitchOn = 1u;                  // NVRAM navi48-n44hdmirates
// Why an adoption did not happen (property Navi48,HdmiCRates); 0 = adopted.
enum Why : uint32_t { kOk = 0, kOff = 1, kState = 2, kNotLit = 3, kRaster = 4, kNoSink = 5, kEdid = 6, kMain = 7, kClocks = 8, kTable = 9, kMemory = 10 };
constexpr const char *why_name(uint32_t w) {
    return w == kOk ? "adopted" : w == kOff ? "off (NVRAM navi48-n44hdmirates=1 turns it on)" : w == kState ? "the engine is not free (a second DisplayPort link, or adopted already)" :
           w == kNotLit ? "the HDMI-C display is not lit (OTG1 / DIG2 back end / plane)" : w == kRaster ? "OTG1 does not scan the boot path's 1920x1080@60" :
           w == kNoSink ? "no sink on the HDMI-C hot-plug line" : w == kEdid ? "no EDID over DDC2" : w == kMain ? "the main display's raster on OTG0 is not readable" :
           w == kClocks ? "the display clocks are not readable" : w == kTable ? "the monitor lists no other 1920x1080 rate the model plans, and the smaller sizes are off" : "no memory";
}
// 0.1.117 (tester report of 4 Dec 2026, rc6v: two HDMI monitors, the second one "1080p only"): the adoption needed two rates. A monitor
// whose EDID has 1920x1080 at 60 Hz only (a 1440p / 4K monitor) was left on the fixed one-mode path, so it had no smaller sizes either.
// One row is a table when the smaller drawing sizes are listed over it (n48dp2m::row_x, steps kDownFirst..): nothing is programmed for
// them, the plane keeps its size and timing.
constexpr bool table_ok(uint32_t rows, bool down) { return rows >= 2u || (rows == 1u && down); }
// 0.1.118 (second report of 4 Dec 2026: the monitor on PHY C is a 3840x2400 panel; 1920x1080 and the 16:9 sizes under it are the wrong shape):
// the monitor's OWN sizes. The plane's two buffers are allocated for the largest plane the layer builds (3840 x 2400) while the boot path's
// raster, plane and registers stay the typed 1920x1080@60; the adoption's table then also lists the EDID's timings of other sizes that fit
// those buffers, the model plans beside the main display and the link carries; a size change is the HDMI row's (0.1.105, run_hdmi_rate).
// Off: NVRAM navi48-nohdmisizes=1 (the table of 0.1.117: 1920x1080 rates and the smaller drawing sizes).
constexpr uint32_t kBigW = 3840u, kBigH = 2400u;
constexpr uint64_t big_bytes() { return ((uint64_t)kBigW * 4ull * kBigH + 0xFFFFull) & ~0xFFFFull; }      // 0x2330000 each, two of them
// The plane's buffers are "big" when they hold more than the 64 KiB multiple a frame of its own size needs (n48d1_geom_make's rule).
constexpr bool big_plane(uint64_t frameBytes, uint64_t bufBytes) { return frameBytes != 0u && bufBytes > ((frameBytes + 0xFFFFull) & ~0xFFFFull); }
// What the table's second pass (other sizes) may use: the buffers, or 0 = the plane's own size only.
constexpr uint64_t size_cap(bool on, uint64_t frameBytes, uint64_t bufBytes) { return on && big_plane(frameBytes, bufBytes) ? bufBytes : 0ull; }
// The aperture length the display nub tells the aux framebuffer: a row of another size is an ordinary row only when its frame fits it
// (Navi48DisplayOps.h n48disp_mode4_ok). `big` = the buffers when rows of other sizes are listed (0 = not), `fits` = that many bytes lie
// inside BAR0 and the allocation. Never smaller than the frame; without `fits` the frame (the rows of other sizes are then not offered).
constexpr uint64_t aper_len(uint64_t frameBytes, uint64_t big, bool fits) { return big > frameBytes && fits ? big : frameBytes; }
static_assert(big_bytes() == 0x2330000ull && big_plane(8294400u, 0x2330000u) && !big_plane(8294400u, 8323072u) && size_cap(true, 8294400u, 8323072u) == 0u &&
              size_cap(true, 8294400u, 0x2330000u) == 0x2330000ull && size_cap(false, 8294400u, 0x2330000u) == 0u && aper_len(8294400u, 0x2330000u, true) == 0x2330000ull &&
              aper_len(8294400u, 0x2330000u, false) == 8294400u && aper_len(8294400u, 0u, true) == 8294400u, "0.1.118: the big plane's arithmetic");
}
#endif
