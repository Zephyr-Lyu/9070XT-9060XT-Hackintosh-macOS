#ifndef DCN41_DP160_MODESET_H
#define DCN41_DP160_MODESET_H
#include "dcn41_dp_modeset.h"
#include "dcn41_dp_restore60.h"
#ifdef __cplusplus
extern "C" {
#endif
/* Separate fixed 160Hz executor and matching restore. Never reinterpret a
 * legacy120 snapshot. Shared memory/power/clock admission belongs to the
 * owning transaction; successful MMIO readback does not grant it.
 * SECONDARY_SYNC requires the HDMI OTG update lock. DLG includes the shared
 * two-display watermarks and requires fixed memory clocks and both owners. */
bool dcn41_dp160_modeset_run(struct dcn41_dp_modeset *,enum dcn41_dp_modeset_stage);
bool dcn41_dp160_modeset_preflight(struct dcn41_dp_modeset *);
bool dcn41_dp160_modeset_pair_ready(struct dcn41_dp_modeset *);
bool dcn41_dp160_modeset_capture(struct dcn41_dp_modeset *,struct dcn41_dp_modeset_snapshot *);
int dcn41_dp160_modeset_precheck(void *,bool (*)(void *,unsigned,uint32_t,uint32_t *),struct dcn41_dp_ms_precheck *);
unsigned dcn41_dp160_modeset_precheck_all(void *,bool (*)(void *,unsigned,uint32_t,uint32_t *),struct dcn41_dp_ms_precheck *,unsigned);
unsigned dcn41_dp160_modeset_snapshot_count(void);
bool dcn41_dp160_modeset_snapshot_word(unsigned,uint32_t *,uint32_t *,uint32_t *);
uint32_t dcn41_dp160_modeset_snapshot_mask(uint32_t,uint32_t);
uint32_t dcn41_dp160_modeset_register_mask(enum dcn41_dp_modeset_stage,uint32_t,uint32_t,bool);
unsigned dcn41_dp160_modeset_step_count(enum dcn41_dp_modeset_stage);
/* 835 (A3): the 4K120 + HDMI165 pair profile, same executor and the SAME snapshot family (dcn41_dp120p_modeset.c). Only the
 * forward executor exists; capture / snapshot / masks / return are the 160 ones (identical register list and masks). */
bool dcn41_dp120p_modeset_run(struct dcn41_dp_modeset *,enum dcn41_dp_modeset_stage);
bool dcn41_dp120p_modeset_preflight(struct dcn41_dp_modeset *);
bool dcn41_dp120p_modeset_pair_ready(struct dcn41_dp_modeset *);
bool dcn41_dp120p_modeset_capture(struct dcn41_dp_modeset *,struct dcn41_dp_modeset_snapshot *);
int dcn41_dp120p_modeset_precheck(void *,bool (*)(void *,unsigned,uint32_t,uint32_t *),struct dcn41_dp_ms_precheck *);
unsigned dcn41_dp120p_modeset_precheck_all(void *,bool (*)(void *,unsigned,uint32_t,uint32_t *),struct dcn41_dp_ms_precheck *,unsigned);
unsigned dcn41_dp120p_modeset_snapshot_count(void);
bool dcn41_dp120p_modeset_snapshot_word(unsigned,uint32_t *,uint32_t *,uint32_t *);
uint32_t dcn41_dp120p_modeset_snapshot_mask(uint32_t,uint32_t);
uint32_t dcn41_dp120p_modeset_register_mask(enum dcn41_dp_modeset_stage,uint32_t,uint32_t,bool);
unsigned dcn41_dp120p_modeset_step_count(enum dcn41_dp_modeset_stage);
/* 837 (A4): the 4K144 (143.85 Hz) + HDMI165 pair profile, same arrangement as the 120 one (dcn41_dp144p_modeset.c). */
bool dcn41_dp144p_modeset_run(struct dcn41_dp_modeset *,enum dcn41_dp_modeset_stage);
bool dcn41_dp144p_modeset_preflight(struct dcn41_dp_modeset *);
bool dcn41_dp144p_modeset_pair_ready(struct dcn41_dp_modeset *);
bool dcn41_dp144p_modeset_capture(struct dcn41_dp_modeset *,struct dcn41_dp_modeset_snapshot *);
int dcn41_dp144p_modeset_precheck(void *,bool (*)(void *,unsigned,uint32_t,uint32_t *),struct dcn41_dp_ms_precheck *);
unsigned dcn41_dp144p_modeset_precheck_all(void *,bool (*)(void *,unsigned,uint32_t,uint32_t *),struct dcn41_dp_ms_precheck *,unsigned);
unsigned dcn41_dp144p_modeset_snapshot_count(void);
bool dcn41_dp144p_modeset_snapshot_word(unsigned,uint32_t *,uint32_t *,uint32_t *);
uint32_t dcn41_dp144p_modeset_snapshot_mask(uint32_t,uint32_t);
uint32_t dcn41_dp144p_modeset_register_mask(enum dcn41_dp_modeset_stage,uint32_t,uint32_t,bool);
unsigned dcn41_dp144p_modeset_step_count(enum dcn41_dp_modeset_stage);
bool dcn41_dp160_restore60_run(struct dcn41_dp_restore60 *,enum dcn41_dp_modeset_stage);
bool dcn41_dp160_restore60_saved(const struct dcn41_dp_modeset_snapshot *,uint32_t,uint32_t,uint32_t *,uint32_t *);
#ifdef __cplusplus
}
#endif
#endif
