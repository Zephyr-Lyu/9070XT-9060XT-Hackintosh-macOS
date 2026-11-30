/* roadmap-4k160 837 (A4): the fixed 4K144 (143.85 Hz) + HDMI165 pair profile, exactly like the 120 one (dcn41_dp120p_modeset.c). One executor implementation, a third immutable profile under
 * its own symbols. The profile header is generated (dp120/gen120.py) from the QUALIFIED 160 header: the same rows in the same
 * order with the same masks, kinds and polls; only values of the primary timing, its deadlines and the shared watermarks differ.
 *
 * DCN41_DP_MODESET_ID stays 160: this is the same snapshot FAMILY as the 160 profile (identical register list, identical BLANK /
 * STOP rows), so a snapshot captured by the 160 executor is valid here and the return from 144 Hz is the unchanged 160 restore
 * (dcn41_dp160_restore60_*). Only the forward executor is instantiated; tests/pair120_test.c (both rates) proves the equivalences. */
#define DCN41_DP_MODESET_PROFILE_HEADER "dcn41_dp144_modeset_profile.h"
#define DCN41_DP_MODESET_ID 160u
#define dcn41_dp_modeset_run dcn41_dp144p_modeset_run
#define dcn41_dp_modeset_preflight dcn41_dp144p_modeset_preflight
#define dcn41_dp_modeset_pair_ready dcn41_dp144p_modeset_pair_ready
#define dcn41_dp_modeset_capture dcn41_dp144p_modeset_capture
#define dcn41_dp_modeset_precheck dcn41_dp144p_modeset_precheck
#define dcn41_dp_modeset_precheck_all dcn41_dp144p_modeset_precheck_all
#define dcn41_dp_modeset_snapshot_count dcn41_dp144p_modeset_snapshot_count
#define dcn41_dp_modeset_snapshot_word dcn41_dp144p_modeset_snapshot_word
#define dcn41_dp_modeset_snapshot_mask dcn41_dp144p_modeset_snapshot_mask
#define dcn41_dp_modeset_register_mask dcn41_dp144p_modeset_register_mask
#define dcn41_dp_modeset_step_count dcn41_dp144p_modeset_step_count
#include "dcn41_dp_modeset.c"
