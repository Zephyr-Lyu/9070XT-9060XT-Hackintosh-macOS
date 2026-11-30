#ifndef DCN41_DP_SOURCE_H
#define DCN41_DP_SOURCE_H
#include "dcn41_dp_phy.h"
#include "dcn41_dp_link.h"
#include "dcn41_dp_stop.h"
#include "dcn41_dp_profile60.h"
#ifdef __cplusplus
extern "C" {
#endif
/* Preparation for a previously routed DIG1/PHYB direct DP SST source.
 * Caller has stopped/drained main scanout and proved clock, pinmux, AUX,
 * sink HBR3x4/TPS4/FEC/downspread, no LTTPR/retimer/power-up delay workaround,
 * shared DMUB/display ownership and HDMI preservation. No global clocks or
 * route changes here. Source/pipeline objects share link->aux and PHY poison.
 * stop must be the completed, unconsumed dcn41_dp_stop_run result on the SAME
 * phy/link and checked IO owner. Source consumes it on its first mutation.
 * qualified and phy->route_qualified require SAME-BOOT proof, including the
 * exact skip_ssc workaround and exclusive firmware ownership; the cached DIG
 * capture does not qualify them. There is no runtime owner supplying this.
 * This function does NOT stop/disable an old PHY or provide manual recovery. */
struct dcn41_dp_source {
 struct dcn41_dp_phy *phy;
 struct dcn41_dp_link *link;
 struct dcn41_dp_stop *stop;
 void *ctx;
 bool (*read)(void *,uint32_t,uint32_t *); /* DMU segment2 offsets */
 bool (*write)(void *,uint32_t,uint32_t);
 bool (*guard)(void *);
 bool qualified;
 bool started,ready,faulted;
 unsigned stage,first_error;
 /* roadmap-4k160 783: CPU-only evidence of the first refusal (copied from existing reads; no extra IO).
  * reason: 1 precondition, 20..27 route_stopped field (FE, FECLK, FEEN, BECLK, BE, BEEN, VIDEO, DPHY), 7 BE connect,
  * 8 FE clock, 9 FE enable, 13 BE clock, 14 route after the stream-encoder setup (784; then 20..27 says which field),
  * 1x DP_CONFIG/SCRAM, 30..38 transmitter ENABLE (packet, ring, probe, deadline, submit, wait deadline, wait error,
  * wait limit, consumed), 3/4/5 AUX stages. reg: last register (bit31 set = DPCD address), value: what it read. */
 struct { unsigned reason; uint32_t reg,value; uint64_t start_us,now_us; int submit_rc,wait_rc; unsigned waits; } diag;
};
/* Narrow Linux enable_dp_output packet: action1, DPmode0, PHYB1/HPD2,
 * connector0 (upstream zero init), HPO0xf4, HBR3 symbol810MHz, four lanes. */
int dcn41_dp_source_enable_packet(uint8_t skip_ssc,struct dcn41_dmub_cmd *);
/* The same packet at another 8b/10b symbol clock: 540000 (HBR2) or 810000 (HBR3) kHz only. */
int dcn41_dp_source_enable_packet_at(uint8_t skip_ssc,uint32_t symbol_khz,struct dcn41_dmub_cmd *);
bool dcn41_dp_source_register(uint32_t offset,bool writing);
bool dcn41_dp_source_prepare(struct dcn41_dp_source *);
/* Manual 4K60 return (dormant, no caller): the same preparation on a FRESH link / source / completed stop, at the profile's captured rate,
 * WITHOUT FEC: sink FEC_READY written 0 and read back, source FEC bits must read clear. Refuses before any IO unless the profile is valid. */
bool dcn41_dp_source_prepare60(struct dcn41_dp_source *,const struct dcn41_dp_profile60 *);
#ifdef __cplusplus
}
#endif
#endif
