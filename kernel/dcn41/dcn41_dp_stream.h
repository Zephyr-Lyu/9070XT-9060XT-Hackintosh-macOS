#ifndef DCN41_DP_STREAM_H
#define DCN41_DP_STREAM_H
#include <stdint.h>
#include <stdbool.h>
#include "dcn41_dp_profile60.h"
#include "dcn41_dp_dyn_profile.h"
#ifdef __cplusplus
extern "C" {
#endif
/* Fixed DIG1 / CTA3840x2160@120 RGB10 DSC16bpp / HBR3x4 / 2px per cycle.
 * All MMIO arguments are offsets in discovered DMU segment2. Source callbacks
 * must be checked and bounded. The owner holds buffers/clock/DP lease, verifies
 * FE=BE=DIG1, OTG0 source, source rate/lane/DSC/ODM and non-HDMI ownership.
 * qualified is a caller proof, not a discovery shortcut. No production caller
 * activates this layer yet. Failure stops IO and latches for the boot. */
struct dcn41_dp_stream_io {
 void *ctx;
 bool (*read)(void *,uint32_t,uint32_t *);
 bool (*write)(void *,uint32_t,uint32_t);
 bool (*aux_read)(void *,uint32_t,uint8_t *,unsigned);
 bool (*aux_write)(void *,uint32_t,const uint8_t *,unsigned);
 bool (*wait_us)(void *,uint32_t);
 bool (*guard)(void *);
};
struct dcn41_dp_stream {
 struct dcn41_dp_stream_io io;
 bool qualified, faulted, mutation_attempted, link_ready, attributes_ready, pps_ready, enabled;
 bool dsc_off;   /* manual 4K60 return instance only (dcn41_dp_stream_dsc_off60); the 4K120 calls refuse it */
 unsigned stage, first_error;
 /* 0 retains the legacy120 selection;160 selects the exact DisplayID target.
  * Bound at the first operation and immutable through training/PPS/video. */
 unsigned target_hz,bound_target_hz;
 /* Optional dynamic stream target (MSA, VID_M/N, vid_n_interval, PPS) for non-reference 4K monitors.
  * NULL keeps every static profile row byte-for-byte unchanged. */
 const struct dcn41_dp_stream_target *custom_target;
};
/* Exact fixed-instance register set for the owner adapter (segment2 offsets). */
bool dcn41_dp_stream_register(uint32_t offset,bool writing);
/* Compatible with dcn41_dp_training_io::pattern, permits TPS1/TPS4 only. */
bool dcn41_dp_stream_pattern(void *,unsigned pattern);
/* Explicit caller confirmation of successful training is required. */
bool dcn41_dp_stream_finish_training(struct dcn41_dp_stream *,bool equalized);
bool dcn41_dp_stream_attributes(struct dcn41_dp_stream *);
bool dcn41_dp_stream_pps_enable(struct dcn41_dp_stream *);
bool dcn41_dp_stream_unblank(struct dcn41_dp_stream *);
/* Manual 4K60 return, on a FRESH stream instance with the same IO, in this order around Codex's stop / prepare60 / training:
 *   dsc_off60 (4K120 stream still routed): video off and drained, GSP11 PPS packet off, secondary stream off, DSC pixel encoding off,
 *             sink DPCD DSC_ENABLE 0 read back - after it dcn41_dp_stop's preconditions hold;
 *   [dcn41_dp_stop_run, dcn41_dp_source_prepare60, dcn41_dp_stream_pattern TPS1/TPS4 via training]
 *   finish_training60: the same SST training exit, NO FEC (the FEC bits must read clear);
 *   attributes60: pixel format / MSA / SDP splitting / GSP11 line / VBID6 / AFMT audio clock back to the profile, sink DSC still off;
 *   unblank60: the forward unblank sequence with the profile's M / N / N interval / FIFO start level.
 * Each refuses before IO when the profile is not valid. A failure latches like the forward calls; nothing is undone. */
bool dcn41_dp_stream_dsc_off60(struct dcn41_dp_stream *,const struct dcn41_dp_profile60 *);
bool dcn41_dp_stream_finish_training60(struct dcn41_dp_stream *,bool equalized);
bool dcn41_dp_stream_attributes60(struct dcn41_dp_stream *,const struct dcn41_dp_profile60 *);
bool dcn41_dp_stream_unblank60(struct dcn41_dp_stream *,const struct dcn41_dp_profile60 *);
#ifdef __cplusplus
}
#endif
#endif
