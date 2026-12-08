// n48_s3_arm_pure.h - may this boot arm the S3 resume? Pure, host-tested (tests/s3arm_test.cpp).
//
// Kernel 0.1.119 (4 Dec 2026, a user's XFX RX 9070 XT with a 2560x1440 144 Hz monitor): black screen after the wake, forced power-off.
// The resume re-creates ONE display layout: the reference monitor's firmware mode. `coldLightRun` lights pipe 0 with the typed plan
// 3840x2160 at 533.25 MHz (dcn/navi48_coldlight.inc), the return to 60 Hz before the sleep and the rate reconciler after it know only
// that monitor's rate pair, and the foreign display's own rate engine (dcn/navi48_main_rate.inc) has no sleep code. NVRAM navi48-s3=2
// (the installer's default on the RX 9070 / 9070 XT) armed the resume on every main display all the same.
// Rule: with a foreign main display (any other monitor, an HDMI main display, every RX 9060 XT) the resume is NOT armed and this
// driver vetoes the system sleep itself: Apple menu > Sleep turns the displays off, the machine stays awake, the picture comes back.
// NVRAM navi48-s3foreign=1 armed it all the same (0.1.119..0.1.151: expect a black screen).
// Kernel 0.1.152 (8 Dec 2026, the RX 9060 XT sleep work): the cold light can now light a foreign DisplayPort main display in its OWN
// firmware mode (the boot capture's words for every mode register, the monitor's boot timing for the stream; dcn/navi48_coldlight.inc),
// and the foreign rate engine brings macOS's rate back after the wake. Still OPT-IN until it is verified on real cards: NVRAM
// navi48-s3foreign=1. It arms only when that path is READY (mainS3Ready + the kept VBIOS window): a DisplayPort main display on
// HBR2 x 4 lanes whose boot timing the boot capture holds completely. An HDMI main display, another link, a table with mixed depths
// or an incomplete capture stays vetoed, with the reason in Navi48,S3Foreign.
#pragma once
#include <stdint.h>
namespace n48s3arm {
enum class Arm : uint32_t { Yes = 0u, ForeignMain = 1u, ForeignNotReady = 2u };
constexpr Arm decide(bool mainForeign, uint32_t nvForeign, bool foreignReady) {
    return !mainForeign ? Arm::Yes : nvForeign != 1u ? Arm::ForeignMain : foreignReady ? Arm::Yes : Arm::ForeignNotReady;
}
constexpr const char *why(Arm a) {
    return a == Arm::ForeignMain
        ? "NOT armed: the main display is not the reference monitor; the resume of a foreign monitor's own mode is still opt-in (NVRAM navi48-s3foreign=1); Sleep turns the displays off, the system stays awake"
        : a == Arm::ForeignNotReady
        ? "NOT armed: navi48-s3foreign=1, but this foreign main display cannot be lit again after a sleep (the reason is in Navi48,S3Foreign and the log); Sleep turns the displays off, the system stays awake"
        : "armed";
}
}   // namespace n48s3arm
