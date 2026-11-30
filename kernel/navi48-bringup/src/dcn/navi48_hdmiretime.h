// HDMI47-BEGIN
// roadmap-4k160 hdmi47: same-clock HDMI rate trial (accel action 111 `hdmiretime`), behind NVRAM navi48-hdmirate=1 latched at start.
#pragma once
#include "navi48_hdmiretime_pure.h"
namespace n48dcn {
constexpr uint32_t kHdmiRetimeAction = 111u;
void hdmiRetimeLatch(bool on);
bool hdmiRetimeOn();
// op 0 = status (read + one 300 ms rate measurement, no write), op 1 = trial 60 -> 50 (3 s) -> 60. Fills rep; returns rep.rc.
uint32_t hdmiRetime(uint32_t op, n48hrt::Report &rep);
// the macOS path of the HDMI nub (ABI 5): the mode scanning now (1 = 60 Hz, 2 = 50 Hz, 0 = unknown / latched), N48_MST_* flags, set_mode -> N48_SMR_*
uint32_t hdmiRetimeMode();
uint32_t hdmiRetimeFlags();
int hdmiRetimeSet(uint32_t mode, uint32_t *now);
// REVIEW 928: mode `mode` (1 = boot raster) of the EDID rate table: its htotal and refresh in mHz; false past the end / table not ready
bool hdmiRetimeRate(uint32_t mode, uint32_t *htotal, uint32_t *mhz);
}
// HDMI47-END
