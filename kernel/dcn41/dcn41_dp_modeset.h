#ifndef DCN41_DP_MODESET_H
#define DCN41_DP_MODESET_H
#include <stdbool.h>
#include <stdint.h>
#include "dcn41_dp_dyn_profile.h"
#ifdef __cplusplus
extern "C" {
#endif
/* Dormant, fixed-board CTA4K120 ODM0+3 executor. No public activation path.
 * The owner must keep both buffers pinned, drain ALL producers, own group locks,
 * close shared admission and retain its clock/scan lease on every failure.
 * guard must also enforce the inter-stage link/PHY ordering described below.
 * MMIO addresses are (discovered DMU segment index, relative DWORD offset).
 */
enum dcn41_dp_modeset_stage {
 DCN41_DP_MS_BLANK, DCN41_DP_MS_STOP, DCN41_DP_MS_DET,
 DCN41_DP_MS_TIMING, DCN41_DP_MS_ODM, DCN41_DP_MS_DSC,
 DCN41_DP_MS_FRONTEND, DCN41_DP_MS_SECONDARY_SYNC, DCN41_DP_MS_DLG,
 DCN41_DP_MS_START_TG, DCN41_DP_MS_UNBLANK, DCN41_DP_MS_STAGE_COUNT
};
enum {
 DCN41_DP_MS_Q_OWNER=1u, DCN41_DP_MS_Q_CLOCKS=2u,
 DCN41_DP_MS_Q_NATIVE=4u, DCN41_DP_MS_Q_SAMPLING=8u,
 DCN41_DP_MS_Q_MOVABLE_CM=16u, DCN41_DP_MS_Q_POWER_RESET=32u,
 DCN41_DP_MS_Q_GROUP_LATCH=64u, DCN41_DP_MS_Q_BUFFERS=128u,
 DCN41_DP_MS_Q_ALL=255u,
 /* Only these3 flags are supplied by the outer lease. The others are earned
  * from real scoped reads / the fixed source-backed target, never caller Q_ALL. */
 DCN41_DP_MS_Q_EXTERNAL=DCN41_DP_MS_Q_OWNER|DCN41_DP_MS_Q_CLOCKS|DCN41_DP_MS_Q_BUFFERS,
 DCN41_DP_MS_Q_PREFLIGHT=DCN41_DP_MS_Q_NATIVE|DCN41_DP_MS_Q_SAMPLING|DCN41_DP_MS_Q_MOVABLE_CM|DCN41_DP_MS_Q_POWER_RESET,
 DCN41_DP_MS_Q_PROGRAM=DCN41_DP_MS_Q_EXTERNAL|DCN41_DP_MS_Q_PREFLIGHT
};
enum { DCN41_DP_MS_E_NONE, DCN41_DP_MS_E_ORDER, DCN41_DP_MS_E_GUARD,
 DCN41_DP_MS_E_READ, DCN41_DP_MS_E_WRITE, DCN41_DP_MS_E_VERIFY,
 DCN41_DP_MS_E_WAIT, DCN41_DP_MS_E_TIMEOUT, DCN41_DP_MS_E_CLOCK };
enum dcn41_dp_modeset_reason {
 DCN41_DP_MS_R_NONE, DCN41_DP_MS_R_SOURCE_NATIVE, DCN41_DP_MS_R_SOURCE_SAMPLING,
 DCN41_DP_MS_R_COLOR_BYPASS, DCN41_DP_MS_R_POWER_RESET,
 DCN41_DP_MS_R_SOURCE_ROUTE, DCN41_DP_MS_R_TARGET_FRONTEND, DCN41_DP_MS_R_PAIR_CONFIG
};
struct dcn41_dp_modeset_io {
 void *ctx;
 bool (*read)(void *,uint32_t segment,uint32_t offset,uint32_t *);
 bool (*write)(void *,uint32_t segment,uint32_t offset,uint32_t);
 bool (*wait_us)(void *,uint32_t);
 uint64_t (*now_us)(void *);
 bool (*guard)(void *,enum dcn41_dp_modeset_stage);
};
struct dcn41_dp_modeset {
 struct dcn41_dp_modeset_io io;
 uint32_t qualifications; /* caller supplies Q_EXTERNAL only */
 uint32_t earned_qualifications;
 /* First failed qualification word; diagnostic only, never an authorization. */
 unsigned reason,check_index,check_segment;
 uint32_t check_offset,check_mask,check_expected,check_observed;
 uint64_t surface_mc,allocation_bytes; /* same full-pitch base on HUBP0+3 */
 unsigned next_stage,stage,step,first_error;
 bool faulted,mutation_attempted,preflight_done,frontend_verified,pair_config_verified;
 uint64_t last_us;
 /* roadmap-4k160 827 (D1b-2): ANOTHER round in the same boot. The caller sets round_reuse before the preflight; then exactly the
  * two preflight rows that say "pipe 3 was never used" (MPCC3 status idle + disabled, DET3 current size 0) may differ, because
  * the previous round of this same transaction used pipe 3. round_tolerated counts them. Nothing else changes. */
 bool round_reuse;
 unsigned round_tolerated;
 /* Optional dynamic timing/DTO/DLG/watermark overlay for non-reference 4K monitors.
  * NULL keeps every static profile row byte-for-byte unchanged. */
 const struct dcn41_dp_dyn_overlay *overlay;
};
/* Before STOP: caller has stopped DIG1 video/PHY. Before UNBLANK: caller has
 * trained the source, enabled FEC/DSC/PPS/video and armed the paired scanout
 * address/group ownership. START_TG deliberately precedes link setup. The
 * stage guard must prove these facts, not merely return an enable flag.
 * Successful completion proves control-register readback, NOT a desktop,
 * an atomic hardware group latch, proper sampling or active buffer lifetime.
 */
bool dcn41_dp_modeset_run(struct dcn41_dp_modeset *,enum dcn41_dp_modeset_stage);
/* Exact per-stage masks. Writing=false includes preflight and poll reads.
 * Zero means forbidden. No DIG/PHY/AUX/firmware writes occur in this executor.
 * Only five explicit HDMI2 timing fields are writable, in SECONDARY_SYNC.
 */
uint32_t dcn41_dp_modeset_register_mask(enum dcn41_dp_modeset_stage,uint32_t segment,uint32_t offset,bool writing);
unsigned dcn41_dp_modeset_step_count(enum dcn41_dp_modeset_stage);
/* Bounded pre-mutation configuration snapshot, no AUX/FIFO/LUT traffic. It
 * requires Q_OWNER and the same checked owner guard but does not require the
 * unproven frontend to become qualified merely to record configuration.
 * This snapshot alone is NOT enough for manual4K60 recovery: source PHY/link,
 * receiver state, stream/PPS and allocation/paired lifetime remain separate.
 * The outer owner binds it to its same-boot generation/lease; no replay API.
 */
#define DCN41_DP_MS_SNAPSHOT_MAX 512u
struct dcn41_dp_modeset_snapshot { uint32_t value[DCN41_DP_MS_SNAPSHOT_MAX]; unsigned count; bool valid; uint32_t profile_id; };
unsigned dcn41_dp_modeset_snapshot_count(void);
bool dcn41_dp_modeset_snapshot_word(unsigned index,uint32_t *segment,uint32_t *offset,uint32_t *mask);
uint32_t dcn41_dp_modeset_snapshot_mask(uint32_t segment,uint32_t offset);
bool dcn41_dp_modeset_capture(struct dcn41_dp_modeset *,struct dcn41_dp_modeset_snapshot *);
/* Call before the owner's620MHz request. BLANK repeats the same checks under
 * its guard; a previous successful observation never authorizes future writes. */
bool dcn41_dp_modeset_preflight(struct dcn41_dp_modeset *);
/* 692: the preflight words, read only, before the producer pause. The update
 * lock rows change while presentation runs and are left to the preflight.
 * Returns -1 when every read word matches, else the failing row index; a
 * failed read reports observed 0xffffffff. Stops at the first failure so a
 * power-gated block is never read past its PG_STATUS row. */
struct dcn41_dp_ms_precheck { unsigned index,segment,reason; uint32_t offset,mask,expected,observed; };
int dcn41_dp_modeset_precheck(void *ctx,bool (*read)(void *,unsigned,uint32_t,uint32_t *),
                              struct dcn41_dp_ms_precheck *out);
unsigned dcn41_dp_modeset_precheck_all(void *ctx,bool (*read)(void *,unsigned,uint32_t,uint32_t *),
                                       struct dcn41_dp_ms_precheck *out,unsigned max);
/* After all stages, before enabling paired Present: freshly verify mode0 unity
 * frontend, bypassed programmed+CURRENT color blocks and shared VTG0 / simple
 * OTG0 lock configuration. Sets Q_GROUP_LATCH as CONFIGURATION qualification
 * only. It does not prove a flip retired: caller still requires pair03_sample,
 * matching both CURRENT/EARLIEST and a later frame before releasing a buffer.
 * The UNBLANK read allowlist includes these bounded control reads. */
bool dcn41_dp_modeset_pair_ready(struct dcn41_dp_modeset *);
#ifdef __cplusplus
}
#endif
#endif
