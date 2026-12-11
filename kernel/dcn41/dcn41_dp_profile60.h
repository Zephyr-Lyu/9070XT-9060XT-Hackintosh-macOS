#ifndef DCN41_DP_PROFILE60_H
#define DCN41_DP_PROFILE60_H
#include <stdbool.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
/* The 4K60 DIG1 / DP1 stream words the manual 4K60 return writes back (dcn41_dp_source_prepare60, dcn41_dp_stream_*60). Read from the live
 * 4K60 stream of the SAME boot before any 4K120 mutation; the register set and order are exactly outputs/DP60-Kayit/dp60-kayit.py STREAM
 * (indexed VPG data ports excluded), so a user-run capture of that tool checks against the same rules on the host.
 * dcn41_dp_profile60_check accepts only the uncompressed SST stream the return can rebuild: OTG0 4000 x 2222 MSA (the installed 4K60),
 * 3840 x 2160 active, 4 lanes, training complete, video live, M/N generator on, no FEC (enable / ready / active), no DSC (encoding type,
 * compressed format), no PPS packet (GSP11 / SEC_CNTL2 PPS), secondary stream off (Codex's dcn41_dp_stop refuses otherwise), Linux SST
 * framing (idle BS 0x2000, VBID on, enhanced frame). The link rate is derived from M / N against the 533.25 MHz 4K60 pixel clock: HBR2
 * or HBR3 within 1 %, else refused. A valid profile is register evidence, not a 4K60 measurement. */
enum { DCN41_DP_P60_COUNT = 31, DCN41_DP_P60_PIXEL_KHZ = 533250 };
enum dcn41_dp_p60_word {
 DCN41_DP_P60_AFMT_CNTL, DCN41_DP_P60_FIFO_CTRL0, DCN41_DP_P60_LINK_CNTL, DCN41_DP_P60_PIXEL_FORMAT, DCN41_DP_P60_MSA_COLORIMETRY,
 DCN41_DP_P60_CONFIG, DCN41_DP_P60_VID_STREAM_CNTL, DCN41_DP_P60_STEER_FIFO, DCN41_DP_P60_MSA_MISC, DCN41_DP_P60_DPHY_INTERNAL_CTRL,
 DCN41_DP_P60_VID_TIMING, DCN41_DP_P60_VID_N, DCN41_DP_P60_VID_M, DCN41_DP_P60_LINK_FRAMING_CNTL, DCN41_DP_P60_VID_MSA_VBID,
 DCN41_DP_P60_DPHY_CNTL, DCN41_DP_P60_TRAINING_PATTERN_SEL, DCN41_DP_P60_DPHY_SYM0, DCN41_DP_P60_PRBS_CNTL, DCN41_DP_P60_SCRAM_CNTL,
 DCN41_DP_P60_SEC_CNTL, DCN41_DP_P60_SEC_FRAMING4, DCN41_DP_P60_MSA_TIMING_PARAM1, DCN41_DP_P60_MSA_TIMING_PARAM2,
 DCN41_DP_P60_MSA_TIMING_PARAM3, DCN41_DP_P60_MSA_TIMING_PARAM4, DCN41_DP_P60_SEC_CNTL2, DCN41_DP_P60_MSA_VBID_MISC,
 DCN41_DP_P60_GSP11_CNTL, DCN41_DP_P60_VPG_GSP_IMMEDIATE_UPDATE_CTRL, DCN41_DP_P60_VPG_GENERIC_STATUS
};
extern const uint32_t dcn41_dp_profile60_regs[DCN41_DP_P60_COUNT];   /* segment2 offsets, in enum order */
struct dcn41_dp_profile60 {
 bool valid;              /* set only by dcn41_dp_profile60_check */
 uint32_t link_khz;       /* 540000 or 810000, derived from M / N */
 uint32_t expected_pixel_khz; /* 0 defaults to DCN41_DP_P60_PIXEL_KHZ (533250) */
 uint16_t expected_htotal;    /* 0 defaults to 4000 */
 uint16_t expected_vtotal;    /* 0 defaults to 2222 */
 uint32_t value[DCN41_DP_P60_COUNT];
};
/* Pure. Sets valid / link_khz on success; on refusal valid = false, link_khz = 0. */
bool dcn41_dp_profile60_check(struct dcn41_dp_profile60 *);
/* Read-only capture through a checked read (false or all-ones refuses), then the check. No write. */
bool dcn41_dp_profile60_capture(struct dcn41_dp_profile60 *, void *ctx, bool (*read)(void *, uint32_t, uint32_t *));
/* DPCD LINK_BW_SET code of a profile rate (0x14 / 0x1e), 0 for anything else. */
uint8_t dcn41_dp_profile60_bw_code(uint32_t link_khz);
#ifdef __cplusplus
}
#endif
#endif
