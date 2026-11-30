// roadmap-4k160 878: WHICH display did the firmware light, and may this driver's display path run on it? Pure: no I/O.
//
// What 12 Nov 2026 showed (after the failed live move of 877 the cables ended up in other ports):
//   * the firmware lights the connected DisplayPort connector with the LOWEST number. The driver adopts that pipe as "the main display"
//     and every engine of the main display (the 60 Hz link, the rounds to 120 / 144 / 160 Hz with DSC, the scan-out geometry of
//     instance 0) is qualified on ONE raster: 3840 x 2160, 4000 x 2222 total, 533.25 MHz. Nothing compared the lit display with it:
//     with the 1080p monitor on the lower connector the 4K's settings went to the 1080p (garbage, a frozen login window) or the 4K was
//     tried as the SECOND display and stopped half way (a white screen);
//   * a boot with the native switch at 0 falls back to the userland activation, which was written for "one DisplayPort display, the
//     second on HDMI". With two DisplayPort displays it is not a fallback any more.
// The rule of 878, decided from reads only, before anything is changed:
//   * the lit display's EDID does not name the qualified raster as its preferred timing -> NOTHING runs (state "failed:foreign-main":
//     the services stand down, macOS keeps the firmware's picture through the framebuffer driver, no acceleration). Whatever the switch;
//   * the lit display is the qualified one, the switch is 1 -> the native boot, as before;
//   * the lit display is the qualified one, the switch is 0, two or more DisplayPort sinks and no HDMI plug -> "failed:needs-native"
//     (the old path cannot serve that layout; the guard re-arms the switch when the last native boot was a verified one);
//   * otherwise "off": the old path, as before (one display, or the second on HDMI).
// The second display may sit on any DisplayPort connector that is not the main one (866); the main one on any (841). So the layouts
// that work are exactly those where the qualified display is on the lowest connected connector; the others now boot CLEAN on one screen.
#ifndef N48_ROLE_PURE_H
#define N48_ROLE_PURE_H
#include <stdint.h>
#include "../vendor/rx4darwin/edid.hpp"
namespace n48role {
constexpr uint32_t kMainW = 3840u, kMainH = 2160u, kMainHTotal = 4000u, kMainVTotal = 2222u, kMainKhz = 533250u;      // dcn/navi48_dp2_model.inc s[0]; the 60 Hz link every round returns to
enum class Main : uint32_t { Unknown = 0, Typed = 1, Foreign = 2 };
struct Info { uint32_t w, h, htotal, vtotal, khz; };
constexpr bool typed(const Info &i) { return i.w == kMainW && i.h == kMainH && i.htotal == kMainHTotal && i.vtotal == kMainVTotal && i.khz == kMainKhz; }
// Unknown = no EDID at all (the framebuffer driver published nothing for the lit connector). An EDID that is there but has no usable
// preferred timing is NOT the qualified display.
inline Main classify(const uint8_t *edid, uint32_t len, Info &i) {
    i = Info{ 0u, 0u, 0u, 0u, 0u };
    if (!edid || len < Edid::BlockSize) return Main::Unknown;
    Edid::DetailedTiming t{};
    if (!Edid::preferredTiming(edid, len, t) || t.interlaced) return Main::Foreign;
    i = Info{ t.hActive, t.vActive, t.hTotal(), t.vTotal(), t.pixelClockKHz };
    return typed(i) ? Main::Typed : Main::Foreign;
}
// DC_GPIO_HPD_Y: the hot-plug pin of connector i in byte i (connectors 0..2 DisplayPort, 3 HDMI). All ones = unreadable = nothing known.
constexpr uint32_t dp_sinks(uint32_t hpdY) { return hpdY == 0xffffffffu ? 0u : (hpdY & 1u) + ((hpdY >> 8) & 1u) + ((hpdY >> 16) & 1u); }
constexpr bool hdmi_plug(uint32_t hpdY) { return hpdY != 0xffffffffu && ((hpdY >> 24) & 1u) != 0u; }
// 879 (generic main display, stage 1): a foreign lit display gets the native boot too - of ITS pipe as the firmware left it (the basic
// scan-out path reads the live raster: n48n_scan_query), ONE display, and none of the rate engines (they are the qualified display's).
// `foreignOk` = false (boot-arg navi48-foreign=0) keeps 878's refusal. With the switch at 0 it is still the refusal: never the old path.
enum class Boot : uint32_t { Off = 0, Native = 1, RefuseForeign = 2, RefuseOldPath = 3, NativeForeign = 4 };
constexpr Boot decide(bool switchOn, Main m, uint32_t dpSinks, bool hdmiPlug, bool foreignOk = false) {
    return m == Main::Foreign ? ((switchOn && foreignOk) ? Boot::NativeForeign : Boot::RefuseForeign) :
           m == Main::Unknown ? (switchOn ? Boot::Native : Boot::Off) :      // nothing known: as before 878 (the native boot then stops at its own "framebuffer" step with nothing changed)
           switchOn ? Boot::Native :
           (dpSinks >= 2u && !hdmiPlug) ? Boot::RefuseOldPath : Boot::Off;
}
// The Navi48,NativeBoot state of a refusal. Both begin with "failed:" and name a step the desktop service cannot resume, so it stands down.
constexpr const char *refusal(Boot b) { return b == Boot::RefuseForeign ? "failed:foreign-main" : b == Boot::RefuseOldPath ? "failed:needs-native" : nullptr; }
// A step of the foreign native boot that stopped: never "off" (the old path) and never a step the desktop service resumes.
constexpr const char *kForeignStop = "failed:foreign-";
// The second display beside a foreign main (stage 1b, NVRAM navi48-foreign2=1): only the typed CEA 1920x1080@60 bring-up (n48dp2m::kBaseTyped),
// whatever the display prefers, and only that one mode: the display clock is what the firmware set for the foreign display.
constexpr uint32_t kForeignSecondBase = 254u;
// 920 (HDMI stage H0): the second display when an HDMI display AND a second DisplayPort sink are both there at boot. Before 920 HDMI always won
// (the typed HDMI stage with its fixed geometry) and the DisplayPort display stayed dark. Now the DisplayPort display keeps the second display (its
// timing and rates come from its own EDID) and the HDMI display is only recorded (its EDID stays readable, "EDID,DDC3"). hdmiFirst = NVRAM
// navi48-hdmi2nd=1: the rule before 920. Without a second DisplayPort sink the HDMI display gets the second display as before.
enum class Second : uint32_t { None = 0, Hdmi = 1, Dp2 = 2 };
constexpr Second second(bool hdmiEdid, bool dp2Sink, bool hdmiFirst) {
    return (hdmiEdid && (hdmiFirst || !dp2Sink)) ? Second::Hdmi : dp2Sink ? Second::Dp2 : Second::None;
}
constexpr const char *main_name(Main m) { return m == Main::Typed ? "qualified" : m == Main::Foreign ? "foreign" : "unknown"; }
}   // namespace n48role
#endif
