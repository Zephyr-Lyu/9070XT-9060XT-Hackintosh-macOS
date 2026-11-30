#ifndef DCN41_DP_PIPELINE_H
#define DCN41_DP_PIPELINE_H
#include "dcn41_dp_link.h"
#include "dcn41_dp_phy.h"
#include "dcn41_dp_stream.h"
#ifdef __cplusplus
extern "C" {
#endif
/* Persistent, single-owner composition of concrete AUX, PHY, training and
 * stream implementations. All fields must outlive the transition. This does
 * not acquire the global mode/SMU/DMUB lease, pin/drain buffers, program
 * timing/DSC/ODM, or publish a macOS mode. Those are prerequisites of qualified,
 * as are a stopped stream, source HBR3x4 configuration and the sink's coding,
 * rate/lane settings and FEC_READY on both ends. It does not infer these from
 * a previously trained 4K60 link. Native AUX pinmux/calibration/timeout state
 * must also be qualified before the first source pattern write.
 * No production mode hook invokes it. Success is a link/stream result only. */
struct dcn41_dp_pipeline {
 struct dcn41_dp_link *link;
 struct dcn41_dp_phy *phy;
 struct dcn41_dp_stream *stream;
 struct dcn41_dp_stream_io stream_io; /* saved checked MMIO owner callbacks */
 void *ctx;
 bool (*guard)(void *);
 bool (*wait_us)(void *,uint32_t);
 bool started,faulted,complete;
 unsigned stage,first_error;
};
bool dcn41_dp_pipeline_start(struct dcn41_dp_pipeline *,const struct dcn41_dp_training_config *);
#ifdef __cplusplus
}
#endif
#endif
