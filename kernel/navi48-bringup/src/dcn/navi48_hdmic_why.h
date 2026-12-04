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
           w == kClocks ? "the display clocks are not readable" : w == kTable ? "the monitor lists no other 1920x1080 rate the model plans" : "no memory";
}
}
#endif
