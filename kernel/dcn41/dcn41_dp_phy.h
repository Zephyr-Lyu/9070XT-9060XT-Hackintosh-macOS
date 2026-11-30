#ifndef DCN41_DP_PHY_H
#define DCN41_DP_PHY_H
#include "dcn41_dmub.h"
#ifdef __cplusplus
extern "C" {
#endif
/* Board-specific common-lane SET_VSEMPH only: PHY B, HPD2, DP connector0x13.
 * No link power/enable/clock command, no HDMI packet. Route qualification must
 * match current VBIOS identity and live DIG1->PHYB/HPD2; constants are evidence
 * from the saved board, not proof about the current boot.
 * Linux v1.7 has no lane_select in this payload: common settings produce four
 * identical packets, as the upstream four-lane loop does. */
int dcn41_dp_phy_packet(uint8_t voltage,uint8_t preemphasis,uint8_t skip_ssc,
                       struct dcn41_dmub_cmd *);
/* roadmap-4k160 799: the same packet at another 8b/10b symbol clock: 540000 (HBR2) or 810000 (HBR3) kHz only.
 * Linux dcn10_link_encoder_dp_set_lane_settings: cntl.pixel_clock = link_rate * LINK_RATE_REF_FREQ_IN_KHZ. */
int dcn41_dp_phy_packet_at(uint8_t voltage,uint8_t preemphasis,uint8_t skip_ssc,uint32_t symbol_khz,
                          struct dcn41_dmub_cmd *);
struct dcn41_dp_phy {
 struct dcn41_dmub_ring *ring;
 void *ctx;
 bool (*guard)(void *); /* shared display/DMUB owner, board route, HPD, stop */
 bool (*consumed)(void *,uint32_t old_wptr,uint32_t next_wptr);
 /* consumed() performs/verifies this firmware's ring-variable bookkeeping.
  * Required, even if a qualified DAL profile implements it as a no-op. */
 uint64_t (*now_us)(void *);
 bool route_qualified,poisoned,mutation_attempted;
 uint8_t skip_ssc; /* exact board workaround flag, 0 or1 */
 unsigned lane,completed;
 int first_error;
 uint32_t symbol_khz; /* 799: 0 = 810000 (HBR3, the forward path); the return to an HBR2 boot link sets 540000 */
};
/* Compatible with dp_link::lanes via an aggregate owner's forwarding callback.
 * TRUE means four packets were consumed plus bookkeeping verified, NOT that
 * voltage has been measured. Actual CR/EQ status is the link witness.
 * False after attempted submission poisons state for this boot. No retries,
 * cleanup, automatic fallback or clock lowering. Caller retains ownership. */
bool dcn41_dp_phy_lanes(void *,uint8_t voltage,uint8_t preemphasis);
#ifdef __cplusplus
}
#endif
#endif
