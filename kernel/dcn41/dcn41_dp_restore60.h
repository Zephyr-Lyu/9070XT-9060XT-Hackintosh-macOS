#ifndef DCN41_DP_RESTORE60_H
#define DCN41_DP_RESTORE60_H
#include <stdbool.h>
#include <stdint.h>
#include "dcn41_dp_modeset.h"
#ifdef __cplusplus
extern "C" {
#endif
/* Dormant register half of the MANUAL 4K60 return (navi48_dp120_coordinator.h stage60 / blank / unblank60). No caller.
 * It replays the pre-4K120 configuration from the dcn41_dp_modeset snapshot over exactly the register set the forward executor wrote
 * (dcn41_dp_ms_steps; every written bit is covered by the snapshot - the host test pins that), in a fixed order:
 *   BLANK      the forward BLANK steps verbatim (both HUBPs blanked; no preflight: the screen is not 4K60 any more);
 *   STOP       the forward STOP steps verbatim (OTG0 / VTG0 off, wait for the OTG clock off) - never replayed, a replay would restart OTG0;
 *   DET .. DLG each stage's written words back to their snapshot bits, in REVERSE step order (data words while the block clock is still on,
 *              clock / enable words last), each verified by readback; W1C clear bits are never strobed;
 *   START_TG   the snapshot bits in FORWARD order (data source, VTG, OTG master enable) and the forward wait for the OTG clock on;
 *   UNBLANK    after the caller's 4K60 link / stream: HUBP0 / HUBP3 DCHUBP_CNTL back to their snapshot bits.
 * Stages must run in that order, each once. The first failure latches (no further IO, no cleanup, no clock change). The owner's guard gets the
 * forward stage id whose register set is touched. Success proves register readback only - the caller measures 60 / 165 before it publishes. */
struct dcn41_dp_restore60 {
 struct dcn41_dp_modeset_io io;
 const struct dcn41_dp_modeset_snapshot *snap;   /* the SAME boot's dcn41_dp_modeset_capture taken before the 4K120 mutation */
 unsigned next_stage,stage,step,first_error;
 bool faulted,mutation_attempted;
 uint64_t last_us;
};
enum { DCN41_DP_R60_E_NONE, DCN41_DP_R60_E_ORDER, DCN41_DP_R60_E_GUARD, DCN41_DP_R60_E_READ, DCN41_DP_R60_E_WRITE, DCN41_DP_R60_E_VERIFY,
       DCN41_DP_R60_E_WAIT, DCN41_DP_R60_E_TIMEOUT, DCN41_DP_R60_E_CLOCK, DCN41_DP_R60_E_SNAPSHOT };
bool dcn41_dp_restore60_run(struct dcn41_dp_restore60 *,enum dcn41_dp_modeset_stage);
/* The snapshot bits a written word must return to; false = the word is not in the snapshot (the stage then refuses before any IO). */
bool dcn41_dp_restore60_saved(const struct dcn41_dp_modeset_snapshot *,uint32_t segment,uint32_t offset,uint32_t *value,uint32_t *mask);
#ifdef __cplusplus
}
#endif
#endif
