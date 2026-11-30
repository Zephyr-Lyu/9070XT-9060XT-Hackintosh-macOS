#pragma once
#include <stdint.h>

// Offline packet builder, deliberately absent from the DMUB send allowlist.
// Linux 238650ef6c7c: enc401_stream_encoder_hdmi_set_stream_attribute ->
// encoder_control_digx_v1_5 -> dig_encoder_stream_setup_parameters_v1_5.
// The HDMI caller leaves cntl.color_depth zero: bitpercolor MUST be zero,
// even though the later HDMI_CONTROL setup specifies RGB8.
namespace n48hdmiencoder {
struct Packet { uint8_t bytes[64]; };
inline bool build(uint32_t clock_khz, unsigned bpc, unsigned otg,
                  unsigned dig, Packet &out) {
    out = {};
    if (clock_khz != 389880 || bpc != 8 || otg != 2 || dig != 3)
        return false;
    out.bytes[0] = 0x80; // DMUB VBIOS
    out.bytes[3] = 12;   // subcommand 0, 12-byte payload
    out.bytes[4] = 3;    // DIGD
    out.bytes[5] = 0x0f; // STREAM_SETUP
    out.bytes[6] = 3;    // HDMI, not the existing DVI value 2
    out.bytes[7] = 4;    // four TMDS lanes
    const uint32_t clock_10khz = clock_khz / 10;
    for (unsigned i=0;i<4;++i)
        out.bytes[8+i] = static_cast<uint8_t>(clock_10khz >> (8*i));
    return true;
}
}
