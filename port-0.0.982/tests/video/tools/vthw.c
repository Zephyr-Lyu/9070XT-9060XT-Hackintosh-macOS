// vthw: which codecs VideoToolbox says it decodes in hardware on this machine (what a browser asks before it picks hardware decode).
#include <VideoToolbox/VideoToolbox.h>
#include <stdio.h>
int main(void) {
    VTRegisterSupplementalVideoDecoderIfAvailable(kCMVideoCodecType_VP9);
    VTRegisterSupplementalVideoDecoderIfAvailable(kCMVideoCodecType_AV1);
    struct { const char *n; CMVideoCodecType t; } c[] = { {"H.264", kCMVideoCodecType_H264}, {"HEVC", kCMVideoCodecType_HEVC}, {"VP9", kCMVideoCodecType_VP9}, {"AV1", kCMVideoCodecType_AV1} };
    for (int i = 0; i < 4; i++) printf("%-6s hardware decode: %s\n", c[i].n, VTIsHardwareDecodeSupported(c[i].t) ? "YES" : "no");
    return 0; }
