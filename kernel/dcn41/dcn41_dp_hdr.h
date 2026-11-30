#ifndef DCN41_DP_HDR_H
#define DCN41_DP_HDR_H
/* HDR stage 2 (0.0.994): the HDR Static Metadata secondary-data packet (CTA-861.3 Dynamic Range and Mastering InfoFrame, sent as a
 * DisplayPort SDP) on the main DisplayPort stream (DIG1 / DP1 / VPG1, the qualified monitor on OTG0).
 *
 * Linux equivalent (v6.x): amdgpu_dm fill_hdr_info_packet (DP header 00 87 1D 4C, payload version 01 length 1A + the 26 InfoFrame
 * bytes), vpg3_update_generic_info_packet (conflict wait, DATA_INDEX = slot * 9, header dword, 8 payload dwords, immediate update) and
 * enc3_update_dp_info_packets (hdr_smd in generic slot 3, DP_SEC_GSP3_ENABLE, the DP_SEC_STREAM_ENABLE master bit).
 * The DSC PPS loader (dcn41_dp_stream_pps_enable) uses the same VPG; its slots are 11-14, this packet's is 3.
 *
 * All MMIO arguments are offsets in DMU segment 2. The caller owns serialization (the display operation lock) and decides when the
 * link is stable; this layer only writes the packet and the enable bits and reads them back. Pure; host-tested
 * (hdr/tests/dp_hdr_test.c). */
#include <stdint.h>
#include <stdbool.h>
#ifdef __cplusplus
extern "C" {
#endif
#define DCN41_DP_HDR_SLOT 3u
#define DCN41_DP_HDR_VSC_SLOT 0u   /* 0.0.995: Linux puts the VSC SDP (colorimetry) in generic slot 0 */
#define DCN41_DP_HDR_SDP_BYTES 36u   /* 4 header bytes + 32 payload bytes */
struct dcn41_dp_hdr_io {
 void *ctx;
 bool (*read)(void *, uint32_t, uint32_t *);
 bool (*write)(void *, uint32_t, uint32_t);
 bool (*wait_us)(void *, uint32_t);
};
/* What the hardware shows now (read only). */
struct dcn41_dp_hdr_state {
 uint32_t sec_cntl, gsp11_cntl, mem_pwr;
 bool gsp3_on;     /* DP_SEC_GSP3_ENABLE (this packet's enable) */
 bool packet_on;   /* DP_SEC_GSP3_ENABLE and DP_SEC_STREAM_ENABLE */
 bool video_on;    /* DP_VID_STREAM_ENABLE */
 bool vsc_on;      /* 0.0.995: DP_SEC_GSP0_ENABLE and MSA MISC1 bit 6 (colorimetry in the VSC SDP) */
 uint32_t msa_misc;
};
/* Results: 0 done; otherwise the failing step (1 read, 2 write, 3 wait, 4 VPG memory did not wake, 5 VPG conflict did not clear,
 * 6 read-back mismatch, 7 bad argument, 8 the DP stream is not sending video). */
int dcn41_dp_hdr_read(const struct dcn41_dp_hdr_io *io, struct dcn41_dp_hdr_state *out);
/* Loads `sdp` (header + payload) into VPG1 generic slot 3, latches it, enables GSP3 and the secondary stream.
 * 0.0.995: `vsc` (or NULL): the DP 1.4 VSC SDP revision 5 with the colorimetry (Linux mod_build_vsc_infopacket) into slot 0, GSP0 on and
 * MSA MISC1 bit 6 set (the sink takes the colorimetry from the VSC SDP, not from MISC0). NULL turns both off (a reload without it). */
int dcn41_dp_hdr_on(const struct dcn41_dp_hdr_io *io, const uint8_t sdp[DCN41_DP_HDR_SDP_BYTES], const uint8_t *vsc);
/* Stops the packet: GSP3 off (0.0.995: and the VSC SDP: GSP0 off, MSA MISC1 bit 6 clear); the secondary-stream master bit is cleared only when nothing else uses it (no GSP/audio enable left in
 * DP_SEC_CNTL and the DSC PPS packet GSP11 off), exactly the state the 60 Hz profile and the stream stop require. */
int dcn41_dp_hdr_off(const struct dcn41_dp_hdr_io *io);
#ifdef __cplusplus
}
#endif
#endif
