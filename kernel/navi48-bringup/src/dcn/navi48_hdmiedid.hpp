#ifndef N48_HDMIEDID_HPP
#define N48_HDMIEDID_HPP
#include <stdint.h>
class Navi48Bringup;
namespace n48dcn {
void hdmiEdidLatch(uint32_t value);
bool hdmiEdidOn();
// Once per boot; called before the HDMI stage even when HDMI is parked.
void hdmiEdidBoot(Navi48Bringup *owner, bool plugged);
// No bus access. Snapshot normalized separately from the raw review property.
uint32_t hdmiEdidSnapshot(uint8_t out[256]);
uint32_t hdmiEdidReadNow(uint8_t out[256], uint32_t *len);   // hp2: the HDMI monitor's EDID now (the second-display slot's HDMI row)
uint32_t hdmiScdcWrite(uint32_t offset, uint32_t value);   // hp3: one SCDC write over DDC3 (TMDS_CONFIG 0x20 / scrambler 2)
bool hdmiEdidMatchesBase(const uint8_t *base);
}
#endif
