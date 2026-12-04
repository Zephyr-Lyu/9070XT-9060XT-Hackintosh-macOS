// n48_s3_arm_pure.h - may this boot arm the S3 resume? Pure, host-tested (tests/s3arm_test.cpp).
//
// Kernel 0.1.119 (4 Dec 2026, a user's XFX RX 9070 XT with a 2560x1440 144 Hz monitor): black screen after the wake, forced power-off.
// The resume re-creates ONE display layout: the reference monitor's firmware mode. `coldLightRun` lights pipe 0 with the typed plan
// 3840x2160 at 533.25 MHz (dcn/navi48_coldlight.inc), the return to 60 Hz before the sleep and the rate reconciler after it know only
// that monitor's rate pair, and the foreign display's own rate engine (dcn/navi48_main_rate.inc) has no sleep code. NVRAM navi48-s3=2
// (the installer's default on the RX 9070 / 9070 XT) armed the resume on every main display all the same.
// Rule: with a foreign main display (any other monitor, an HDMI main display, every RX 9060 XT) the resume is NOT armed and this
// driver vetoes the system sleep itself: Apple menu > Sleep turns the displays off, the machine stays awake, the picture comes back.
// NVRAM navi48-s3foreign=1 arms it all the same (for the work on a resume of the monitor's own mode; expect a black screen today).
#pragma once
#include <stdint.h>
namespace n48s3arm {
enum class Arm : uint32_t { Yes = 0u, ForeignMain = 1u };
constexpr Arm decide(bool mainForeign, uint32_t nvForeign) { return mainForeign && nvForeign != 1u ? Arm::ForeignMain : Arm::Yes; }
constexpr const char *why(Arm a) {
    return a == Arm::ForeignMain
        ? "NOT armed: the main display is not the reference monitor and the resume can only light that one (3840x2160); Sleep turns the displays off, the system stays awake"
        : "armed";
}
}   // namespace n48s3arm
