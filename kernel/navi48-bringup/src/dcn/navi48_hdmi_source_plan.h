#pragma once
#include "navi48_hdmi_fields.h"
// Partial HDMI3 encoder plan for the captured 1080p144/165 RGB/8bpc target.
// NOT a complete modeset: firmware clock/PHY setup, frontend HDMI mode,
// infoframes, timing/deadlines, blanking, locking and rollback are external.
// No call site is permitted in the active driver until those are implemented.
namespace n48hdmisource {
struct Update { uint32_t reg, mask, value, write_zero; };
struct Plan { Update updates[2]; unsigned count; };
inline bool build(uint32_t clock_khz,unsigned bpc,unsigned otg,unsigned dig,Plan &p){
    using namespace n48hdmifields;
    p={};
    if((clock_khz!=389880 && clock_khz!=328430 && clock_khz!=288790) || bpc!=8 || otg!=2 || dig!=3)return false;
    const uint32_t mask=HDMI_KEEPOUT_MODE|HDMI_DATA_SCRAMBLE_EN|HDMI_CLOCK_CHANNEL_RATE|
      HDMI_NO_EXTRA_NULL_PACKET_FILLED|HDMI_PACKET_GEN_VERSION|TMDS_PIXEL_ENCODING|
      TMDS_COLOR_FORMAT|HDMI_DEEP_COLOR_ENABLE|HDMI_DEEP_COLOR_DEPTH;
    const uint32_t value=HDMI_KEEPOUT_MODE|HDMI_NO_EXTRA_NULL_PACKET_FILLED|HDMI_PACKET_GEN_VERSION|
      (clock_khz>340000?(HDMI_DATA_SCRAMBLE_EN|HDMI_CLOCK_CHANNEL_RATE):0);
    // Error ACK is write-one-to-clear: never echo a sampled one into a write.
    p.updates[0]={DIG3_HDMI_CONTROL,mask,value,HDMI_ERROR_ACK};
    // Existing DCN401 HDMI mode generator selects divide-by-four. This update
    // touches only OTG2's field, never DPDTO0 or another output's divider.
    p.updates[1]={OTG_PIXEL_RATE_DIV,OTG2_TMDS_PIXEL_RATE_DIV,OTG2_TMDS_PIXEL_RATE_DIV,0};
    p.count=2;return true;
}
inline uint32_t merge(const Update &u,uint32_t before){return ((before&~u.mask)|(u.value&u.mask))&~u.write_zero;}
} // namespace n48hdmisource
