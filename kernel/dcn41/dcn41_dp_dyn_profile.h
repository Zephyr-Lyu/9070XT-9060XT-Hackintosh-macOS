/* Dynamic 4K ODM 2:1 + DSC register overlay and stream target builder.
 * Plain C11, pure CPU math, zero hardware IO.
 *
 * When a non-reference 4K DisplayPort 1.4 DSC monitor runs through the proven
 * dcn41_dp160_modeset / dcn41_dp_stream executors, only the timing, DP DTO,
 * global sync, VTG, HUBPREQ0/3 DLG/TTU, and DCHUBBUB watermark register values
 * vary with the monitor's EDID timing and AMD DML 2.1 output. All other steps
 * (ODM 2:1 topology, 16 bpp 8-slice DSC 1.2 PPS/DSCC0/3, frontend bypass,
 * secondary sync) remain identical to the qualified 4K160 profile.
 *
 * Overlay lookup keys strictly on (stage, segment, offset, mask) so duplicate
 * offsets with different masks (e.g. VTG0_CONTROL 0x0530 bit 31 vs 0x7fff7fff,
 * OTG0_OTG_V_SYNC_A_CNTL 0x1b3a stage 3 mask 0x1 vs stage 5 mask 0x100) are
 * never clobbered.
 */
#ifndef DCN41_DP_DYN_PROFILE_H
#define DCN41_DP_DYN_PROFILE_H
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include "../dml/n48dml.h"
#ifdef __cplusplus
extern "C" {
#endif

enum {
 DCN41_DP_DYN_MAX_ENTRIES = 80u,
 DCN41_DP_DYN_DTO_REF_HZ = 720000000u,
 DCN41_DP_DYN_VID_N = 32768u,
 DCN41_DP_DYN_HBR2_KHZ = 540000u,
 DCN41_DP_DYN_HBR3_KHZ = 810000u
};

struct dcn41_dp_dyn_timing {
 uint32_t h_active, v_active;
 uint32_t h_total, v_total;
 uint32_t h_front, h_sync;
 uint32_t v_front, v_sync;
 uint32_t pixel_khz;
 bool h_sync_neg, v_sync_neg;
};

struct dcn41_dp_stream_target {
 uint32_t pixel_khz;
 uint16_t msa_htotal, msa_vtotal;
 uint16_t msa_hstart, msa_vstart;
 uint16_t msa_hsync, msa_vsync;
 uint16_t msa_hwidth, msa_vheight;
 uint8_t msa_hsync_neg, msa_vsync_neg;
 uint32_t vid_m, vid_n;
 uint8_t vid_n_interval;   /* 0=1px, 1=2px (>720M), 2=4px (>1440M), 3=8px (>2880M) per dcn401_resource.c */
 const unsigned char *pps; /* NULL -> default 3840x2160 10bpc 16bpp 8-slice PPS */
 bool valid;
};

struct dcn41_dp_dyn_entry {
 uint8_t stage;
 uint8_t segment;
 uint16_t offset;
 uint32_t mask;
 uint32_t value;
};

struct dcn41_dp_dyn_overlay {
 uint32_t pixel_khz;
 uint32_t dp_dto_modulo;
 uint32_t dp_dto_phase;
 uint8_t dp_dto_int;
 uint16_t htotal_m1, vtotal_m1;
 uint16_t boot_htotal_m1, boot_vtotal_m1;
 uint8_t count;
 bool valid;
 struct dcn41_dp_dyn_entry entries[DCN41_DP_DYN_MAX_ENTRIES];
};

/* Single-pipe 4K60 promote overlay for coldlight (kPipe0Dig1 / planFor(conn)). */
struct dcn41_dp_promote60_overlay {
 uint32_t pixel_khz;
 uint32_t msa[4];          /* DP_MSA_TIMING_PARAM1..4 */
 uint16_t htotal_m1, vtotal_m1;
 uint8_t count;
 bool valid;
 struct dcn41_dp_dyn_entry entries[40];
};

static inline bool dcn41_dp_dyn_push(struct dcn41_dp_dyn_overlay *ov,
                                     uint8_t stage, uint8_t segment, uint16_t offset,
                                     uint32_t mask, uint32_t value) {
 if (!ov || ov->count >= DCN41_DP_DYN_MAX_ENTRIES) return false;
 struct dcn41_dp_dyn_entry *e = &ov->entries[ov->count++];
 e->stage = stage;
 e->segment = segment;
 e->offset = offset;
 e->mask = mask;
 e->value = value;
 return true;
}

static inline bool dcn41_dp_dyn_lookup(const struct dcn41_dp_dyn_overlay *ov,
                                       unsigned stage, unsigned segment, uint32_t offset,
                                       uint32_t mask, uint32_t *out_value) {
 if (!ov || !ov->valid || !out_value) return false;
 for (unsigned i = 0; i < ov->count && i < DCN41_DP_DYN_MAX_ENTRIES; ++i) {
  const struct dcn41_dp_dyn_entry *e = &ov->entries[i];
  if ((unsigned)e->stage == stage && (unsigned)e->segment == segment &&
      (uint32_t)e->offset == offset && e->mask == mask) {
   *out_value = e->value;
   return true;
  }
 }
 return false;
}

static inline bool dcn41_dp_dyn_timing_ok(const struct dcn41_dp_dyn_timing *t) {
 if (!t || t->h_active != 3840u || t->v_active != 2160u) return false;
 if (t->h_total <= t->h_active || t->v_total <= t->v_active) return false;
 if (t->h_total > 0x7fffu || t->v_total > 0x7fffu) return false;
 if (!t->h_front || !t->h_sync || !t->v_front || !t->v_sync) return false;
 if (t->h_front + t->h_sync >= t->h_total - t->h_active) return false;
 if (t->v_front + t->v_sync >= t->v_total - t->v_active) return false;
 if (t->pixel_khz < 500000u || t->pixel_khz > 2000000u) return false;
 return true;
}

static inline uint32_t dcn41_dp_dyn_vid_m(uint32_t pixel_khz, uint32_t link_khz) {
 if (!pixel_khz || !link_khz) return 0u;
 return (uint32_t)(((uint64_t)pixel_khz * (uint64_t)DCN41_DP_DYN_VID_N + (uint64_t)(link_khz / 2u)) / (uint64_t)link_khz);
}

static inline bool dcn41_dp_dyn_build_target(const struct dcn41_dp_dyn_timing *t,
                                             uint32_t link_khz,
                                             struct dcn41_dp_stream_target *st) {
 if (!st) return false;
 st->valid = false;
 if (!dcn41_dp_dyn_timing_ok(t)) return false;
 if (!link_khz) link_khz = DCN41_DP_DYN_HBR3_KHZ;
 if (link_khz != DCN41_DP_DYN_HBR2_KHZ && link_khz != DCN41_DP_DYN_HBR3_KHZ) return false;
 const uint32_t h_blank_start = t->h_total - t->h_front;
 const uint32_t h_blank_end = h_blank_start - t->h_active;
 const uint32_t v_blank_start = t->v_total - t->v_front;
 const uint32_t v_blank_end = v_blank_start - t->v_active;
 const uint32_t vid_m = dcn41_dp_dyn_vid_m(t->pixel_khz, link_khz);
 if (!vid_m || vid_m > 0xffffffu) return false;
 st->pixel_khz = t->pixel_khz;
 st->msa_htotal = (uint16_t)t->h_total;
 st->msa_vtotal = (uint16_t)t->v_total;
 st->msa_hstart = (uint16_t)h_blank_end;
 st->msa_vstart = (uint16_t)v_blank_end;
 st->msa_hsync = (uint16_t)t->h_sync;
 st->msa_vsync = (uint16_t)t->v_sync;
 st->msa_hwidth = (uint16_t)t->h_active;
 st->msa_vheight = (uint16_t)t->v_active;
 st->msa_hsync_neg = t->h_sync_neg ? 1u : 0u;
 st->msa_vsync_neg = t->v_sync_neg ? 1u : 0u;
 st->vid_m = vid_m;
 st->vid_n = DCN41_DP_DYN_VID_N;
 st->vid_n_interval = (t->pixel_khz > 2880000u) ? 3u :
                      (t->pixel_khz > 1440000u) ? 2u :
                      (t->pixel_khz > 720000u) ? 1u : 0u;
 st->pps = NULL;
 st->valid = true;
 return true;
}

static inline bool dcn41_dp_dyn_push_pipe_dlg(struct dcn41_dp_dyn_overlay *ov,
                                              uint16_t base_delta,
                                              const struct n48dml_pipe *p) {
 if (!ov || !p || !p->refcyc_per_htotal) return false;
 if (p->refcyc_per_htotal > 0x001fffffu || p->dlg_vblank_end > 0x7fffu ||
     p->refcyc_h_blank_end > 0x1fffu || p->min_dst_y_next_start > 0x0003ffffu ||
     p->dst_y_prefetch > 0xffu || p->vratio_prefetch > 0x003fffffu ||
     p->ref_freq_to_pix_freq > 0x001fffffu || p->refcyc_per_line_delivery_l > 0x1fffu ||
     p->refcyc_per_line_delivery_pre_l > 0x1fffu || p->dst_y_after_scaler > 0x7u ||
     p->refcyc_x_after_scaler > 0x1fffu || p->min_ttu_vblank > 0x00ffffffu ||
     p->qos_level_high_wm > 0x3fffu || p->qos_level_low_wm > 0x3fffu ||
     p->refcyc_per_req_delivery_l > 0x007fffffu || p->refcyc_per_req_delivery_pre_l > 0x007fffffu)
  return false;
 return dcn41_dp_dyn_push(ov, 8u, 2u, (uint16_t)(0x63du + base_delta), 0x001fffffu, p->refcyc_per_htotal) &&
        dcn41_dp_dyn_push(ov, 8u, 2u, (uint16_t)(0x63bu + base_delta), 0x7fff1fffu,
                          (p->dlg_vblank_end << 16) | p->refcyc_h_blank_end) &&
        dcn41_dp_dyn_push(ov, 8u, 2u, (uint16_t)(0x63cu + base_delta), 0x0003ffffu, p->min_dst_y_next_start) &&
        dcn41_dp_dyn_push(ov, 8u, 2u, (uint16_t)(0x63fu + base_delta), 0xff3fffffu,
                          (p->dst_y_prefetch << 24) | p->vratio_prefetch) &&
        dcn41_dp_dyn_push(ov, 8u, 2u, (uint16_t)(0x654u + base_delta), 0x001fffffu, p->ref_freq_to_pix_freq) &&
        dcn41_dp_dyn_push(ov, 8u, 2u, (uint16_t)(0x652u + base_delta), 0x1fff1fffu, p->refcyc_per_line_delivery_l) &&
        dcn41_dp_dyn_push(ov, 8u, 2u, (uint16_t)(0x651u + base_delta), 0x1fff1fffu, p->refcyc_per_line_delivery_pre_l) &&
        dcn41_dp_dyn_push(ov, 8u, 2u, (uint16_t)(0x63eu + base_delta), 0x00071fffu,
                          (p->dst_y_after_scaler << 16) | p->refcyc_x_after_scaler) &&
        dcn41_dp_dyn_push(ov, 8u, 2u, (uint16_t)(0x622u + base_delta), 0xf0ffffffu, 0xe0000000u | p->min_ttu_vblank) &&
        dcn41_dp_dyn_push(ov, 8u, 2u, (uint16_t)(0x621u + base_delta), 0x3fff3fffu,
                          (p->qos_level_high_wm << 16) | p->qos_level_low_wm) &&
        dcn41_dp_dyn_push(ov, 8u, 2u, (uint16_t)(0x623u + base_delta), 0x1f7fffffu,
                          0x08000000u | p->refcyc_per_req_delivery_l) &&
        dcn41_dp_dyn_push(ov, 8u, 2u, (uint16_t)(0x624u + base_delta), 0x007fffffu, p->refcyc_per_req_delivery_pre_l);
}

static inline bool dcn41_dp_dyn_valid(const struct dcn41_dp_dyn_overlay *ov) {
 if (!ov || !ov->valid || !ov->count || ov->count > DCN41_DP_DYN_MAX_ENTRIES) return false;
 if (!ov->dp_dto_modulo || ov->dp_dto_phase >= ov->dp_dto_modulo || ov->dp_dto_int > 4u) return false;
 if (ov->htotal_m1 < 3840u || ov->vtotal_m1 < 2160u) return false;
 for (unsigned i = 0; i < ov->count; ++i) {
  const struct dcn41_dp_dyn_entry *e = &ov->entries[i];
  if (!e->mask || (e->value & ~e->mask) != 0u) return false;
 }
 return true;
}

/* Build the ODM 2:1 + DSC dynamic overlay and stream target from timing + DML 2.1 output.
 * dto_modulo_hz == 0 defaults to 720,000,000 Hz (DPREFCLK). link_khz == 0 defaults to 810,000 kHz (HBR3). */
static inline bool dcn41_dp_dyn_build(const struct dcn41_dp_dyn_timing *t,
                                      const struct n48dml_out *dml,
                                      uint32_t dto_modulo_hz,
                                      uint32_t link_khz,
                                      struct dcn41_dp_dyn_overlay *ov,
                                      struct dcn41_dp_stream_target *st) {
 if (ov) {
  ov->valid = false;
  ov->count = 0;
 }
 if (st) st->valid = false;
 if (!dcn41_dp_dyn_timing_ok(t) || !dml || !dml->supported || !dml->programmed) return false;
 const struct n48dml_stream_out *so = &dml->stream[0];
 if (so->num_odms != 2u || so->num_dpps != 2u) return false;

 const uint32_t h_blank_start = t->h_total - t->h_front;
 const uint32_t h_blank_end = h_blank_start - t->h_active;
 const uint32_t v_blank_start = t->v_total - t->v_front;
 const uint32_t v_blank_end = v_blank_start - t->v_active;
 const uint32_t v_blank = t->v_total - t->v_active;
 if (!so->vstartup_lines || so->vstartup_lines >= v_blank || so->vstartup_lines > 0x3ffu) return false;
 if (so->vupdate_width_pixels > 0x3ffu || so->vupdate_offset_pixels > 0xffffu || so->vready_offset_pixels > 0xffffu) return false;
 if (dml->wm_urgent > 0x3fffu || dml->wm_frac_urg_bw_nom > 0x3ffu ||
     dml->wm_sr_enter > 0xffffu || dml->wm_sr_exit > 0xffffu) return false;

 if (!dto_modulo_hz) dto_modulo_hz = DCN41_DP_DYN_DTO_REF_HZ;
 const uint64_t pclk_hz = (uint64_t)t->pixel_khz * 1000ull;
 const uint64_t dto_int = pclk_hz / (uint64_t)dto_modulo_hz;
 const uint64_t dto_phase = pclk_hz % (uint64_t)dto_modulo_hz;
 if (dto_int > 4u || dto_phase >= (uint64_t)dto_modulo_hz) return false;

 const uint32_t fp2 = (so->vstartup_lines > v_blank_end + 1u) ? (so->vstartup_lines - (v_blank_end + 1u)) : 0u;
 if (v_blank_start > 0x7fffu || fp2 > 0x7fffu) return false;

 if (st && !dcn41_dp_dyn_build_target(t, link_khz ? link_khz : DCN41_DP_DYN_HBR3_KHZ, st)) return false;

 if (ov) {
  ov->pixel_khz = t->pixel_khz;
  ov->dp_dto_modulo = dto_modulo_hz;
  ov->dp_dto_phase = (uint32_t)dto_phase;
  ov->dp_dto_int = (uint8_t)dto_int;
  ov->htotal_m1 = (uint16_t)(t->h_total - 1u);
  ov->vtotal_m1 = (uint16_t)(t->v_total - 1u);
  ov->boot_htotal_m1 = 0u;
  ov->boot_vtotal_m1 = 0u;

  bool ok =
   /* Stage 3 (DCN41_DP_MS_TIMING): OTG0 timing, sync, polarity, global sync */
   dcn41_dp_dyn_push(ov, 3u, 2u, 0x1b2au, 0x00007fffu, t->h_total - 1u) &&
   dcn41_dp_dyn_push(ov, 3u, 2u, 0x1b2cu, 0x7fff7fffu, t->h_sync << 16) &&
   dcn41_dp_dyn_push(ov, 3u, 2u, 0x1b2bu, 0x7fff7fffu, (h_blank_end << 16) | h_blank_start) &&
   dcn41_dp_dyn_push(ov, 3u, 2u, 0x1b2du, 0x00000001u, t->h_sync_neg ? 1u : 0u) &&
   dcn41_dp_dyn_push(ov, 3u, 2u, 0x1b2fu, 0x00007fffu, t->v_total - 1u) &&
   dcn41_dp_dyn_push(ov, 3u, 2u, 0x1b39u, 0x7fff7fffu, t->v_sync << 16) &&
   dcn41_dp_dyn_push(ov, 3u, 2u, 0x1b38u, 0x7fff7fffu, (v_blank_end << 16) | v_blank_start) &&
   dcn41_dp_dyn_push(ov, 3u, 2u, 0x1b3au, 0x00000001u, t->v_sync_neg ? 1u : 0u) &&
   dcn41_dp_dyn_push(ov, 3u, 2u, 0x1b85u, 0x000003ffu, so->vstartup_lines) &&
   dcn41_dp_dyn_push(ov, 3u, 2u, 0x1b86u, 0x03ffffffu, (so->vupdate_width_pixels << 16) | so->vupdate_offset_pixels) &&
   dcn41_dp_dyn_push(ov, 3u, 2u, 0x1b87u, 0x0000ffffu, so->vready_offset_pixels) &&
   /* Stage 4 (DCN41_DP_MS_ODM): DP_DTO0 phase, modulo, integer divider */
   dcn41_dp_dyn_push(ov, 4u, 1u, 0x0081u, 0xffffffffu, (uint32_t)dto_phase) &&
   dcn41_dp_dyn_push(ov, 4u, 1u, 0x0082u, 0xffffffffu, dto_modulo_hz) &&
   dcn41_dp_dyn_push(ov, 4u, 1u, 0x006fu, 0x0000001eu, ((uint32_t)dto_int << 1)) &&
   /* Stage 8 (DCN41_DP_MS_DLG): HUBPREQ0 & HUBPREQ3 DLG/TTU */
   dcn41_dp_dyn_push_pipe_dlg(ov, 0x000u, &so->pipe[0]) &&
   dcn41_dp_dyn_push_pipe_dlg(ov, 0x294u, &so->pipe[1]);

  /* Stage 8 (DCN41_DP_MS_DLG): DCHUBBUB ARB watermarks (sets A & B) */
  static const uint16_t kUrgRegs[8] = { 0x4feu, 0x500u, 0x501u, 0x4ffu, 0x511u, 0x513u, 0x514u, 0x512u };
  static const uint16_t kFclkRegs[2] = { 0x50cu, 0x51fu };
  static const uint16_t kFracRegs[6] = { 0x50eu, 0x50fu, 0x510u, 0x521u, 0x522u, 0x523u };
  static const uint16_t kSrEnterRegs[8] = { 0x502u, 0x504u, 0x506u, 0x508u, 0x515u, 0x517u, 0x519u, 0x51bu };
  static const uint16_t kSrExitRegs[8] = { 0x503u, 0x505u, 0x507u, 0x509u, 0x516u, 0x518u, 0x51au, 0x51cu };
  for (unsigned i = 0; ok && i < 8u; ++i) ok = dcn41_dp_dyn_push(ov, 8u, 2u, kUrgRegs[i], 0x00003fffu, dml->wm_urgent);
  for (unsigned i = 0; ok && i < 2u; ++i) ok = dcn41_dp_dyn_push(ov, 8u, 2u, kFclkRegs[i], 0x0000ffffu, dml->wm_urgent);
  for (unsigned i = 0; ok && i < 6u; ++i) ok = dcn41_dp_dyn_push(ov, 8u, 2u, kFracRegs[i], 0x000003ffu, dml->wm_frac_urg_bw_nom);
  for (unsigned i = 0; ok && i < 8u; ++i) ok = dcn41_dp_dyn_push(ov, 8u, 2u, kSrEnterRegs[i], 0x0000ffffu, dml->wm_sr_enter);
  for (unsigned i = 0; ok && i < 8u; ++i) ok = dcn41_dp_dyn_push(ov, 8u, 2u, kSrExitRegs[i], 0x0000ffffu, dml->wm_sr_exit);

  /* Stage 9 (DCN41_DP_MS_START_TG): VTG0_CONTROL timing fields (never bit 31) */
  ok = ok && dcn41_dp_dyn_push(ov, 9u, 2u, 0x0530u, 0x7fff7fffu, (v_blank_start << 16) | fp2);
  if (!ok) {
   ov->valid = false;
   return false;
  }
  ov->valid = true;
  if (!dcn41_dp_dyn_valid(ov)) {
   ov->valid = false;
   return false;
  }
 }
 return true;
}

static inline bool dcn41_dp_promote60_push(struct dcn41_dp_promote60_overlay *ov,
                                           uint8_t segment, uint16_t offset,
                                           uint32_t mask, uint32_t value) {
 if (!ov || ov->count >= 40u) return false;
 struct dcn41_dp_dyn_entry *e = &ov->entries[ov->count++];
 e->stage = 0u;
 e->segment = segment;
 e->offset = offset;
 e->mask = mask;
 e->value = value;
 return true;
}

static inline bool dcn41_dp_promote60_lookup(const struct dcn41_dp_promote60_overlay *ov,
                                             unsigned segment, uint32_t offset,
                                             uint32_t mask, uint32_t *out_value) {
 if (!ov || !ov->valid || !out_value) return false;
 for (unsigned i = 0; i < ov->count && i < 40u; ++i) {
  const struct dcn41_dp_dyn_entry *e = &ov->entries[i];
  if ((unsigned)e->segment == segment && (uint32_t)e->offset == offset &&
      (e->mask == 0xffffffffu || e->mask == mask)) {
   *out_value = e->value;
   return true;
  }
 }
 return false;
}

/* Build single-pipe 4K60 overlay for coldlight same-connector 4K promote. */
static inline bool dcn41_dp_promote60_build(const struct dcn41_dp_dyn_timing *t,
                                            const struct n48dml_out *dml,
                                            struct dcn41_dp_promote60_overlay *ov) {
 if (!ov) return false;
 ov->valid = false;
 ov->count = 0;
 if (!dcn41_dp_dyn_timing_ok(t) || !dml || !dml->supported || !dml->programmed) return false;
 const struct n48dml_stream_out *so = &dml->stream[0];
 if (so->num_odms != 1u || so->num_dpps != 1u) return false;
 const struct n48dml_pipe *p = &so->pipe[0];
 if (!p->refcyc_per_htotal) return false;

 const uint32_t h_blank_start = t->h_total - t->h_front;
 const uint32_t h_blank_end = h_blank_start - t->h_active;
 const uint32_t v_blank_start = t->v_total - t->v_front;
 const uint32_t v_blank_end = v_blank_start - t->v_active;
 const uint32_t v_blank = t->v_total - t->v_active;
 if (!so->vstartup_lines || so->vstartup_lines >= v_blank || so->vstartup_lines > 0x3ffu) return false;

 const uint64_t pclk_hz = (uint64_t)t->pixel_khz * 1000ull;
 const uint64_t dto_int = pclk_hz / (uint64_t)DCN41_DP_DYN_DTO_REF_HZ;
 const uint64_t dto_phase = pclk_hz % (uint64_t)DCN41_DP_DYN_DTO_REF_HZ;
 if (dto_int > 1u) return false;

 const uint32_t fp2 = (so->vstartup_lines > v_blank_end + 1u) ? (so->vstartup_lines - (v_blank_end + 1u)) : 0u;
 const uint32_t vint2 = so->vstartup_lines > 1u ? (so->vstartup_lines - 1u) : 1u;
 const uint32_t pstate = so->pstate_keepout_start_lines <= 0x7fffu ? so->pstate_keepout_start_lines : 0x7fffu;

 ov->pixel_khz = t->pixel_khz;
 ov->htotal_m1 = (uint16_t)(t->h_total - 1u);
 ov->vtotal_m1 = (uint16_t)(t->v_total - 1u);
 ov->msa[0] = (t->h_total << 16) | t->v_total;
 ov->msa[1] = (h_blank_end << 16) | v_blank_end;
 ov->msa[2] = (t->h_sync << 16) | (t->h_sync_neg ? (1u << 31) : 0u) | t->v_sync | (t->v_sync_neg ? (1u << 15) : 0u);
 ov->msa[3] = (t->h_active << 16) | t->v_active;

 bool ok =
  /* Segment 1: DP DTO0 */
  dcn41_dp_promote60_push(ov, 1u, 0x0081u, 0xffffffffu, (uint32_t)dto_phase) &&
  dcn41_dp_promote60_push(ov, 1u, 0x0082u, 0xffffffffu, DCN41_DP_DYN_DTO_REF_HZ) &&
  dcn41_dp_promote60_push(ov, 1u, 0x006fu, 0x0000001eu, ((uint32_t)dto_int << 1)) &&
  /* Segment 2: OTG0 timing + global sync + VTG0 */
  dcn41_dp_promote60_push(ov, 2u, 0x1b2au, 0xffffffffu, t->h_total - 1u) &&
  dcn41_dp_promote60_push(ov, 2u, 0x1b2cu, 0x7fff7fffu, t->h_sync << 16) &&
  dcn41_dp_promote60_push(ov, 2u, 0x1b2bu, 0x7fff7fffu, (h_blank_end << 16) | h_blank_start) &&
  dcn41_dp_promote60_push(ov, 2u, 0x1b2du, 0x00000001u, t->h_sync_neg ? 1u : 0u) &&
  dcn41_dp_promote60_push(ov, 2u, 0x1b2fu, 0xffffffffu, t->v_total - 1u) &&
  dcn41_dp_promote60_push(ov, 2u, 0x1b30u, 0xffffffffu, t->v_total - 1u) &&
  dcn41_dp_promote60_push(ov, 2u, 0x1b31u, 0xffffffffu, t->v_total - 1u) &&
  dcn41_dp_promote60_push(ov, 2u, 0x1b39u, 0x7fff7fffu, t->v_sync << 16) &&
  dcn41_dp_promote60_push(ov, 2u, 0x1b38u, 0x7fff7fffu, (v_blank_end << 16) | v_blank_start) &&
  dcn41_dp_promote60_push(ov, 2u, 0x1b3au, 0x00000001u, t->v_sync_neg ? 1u : 0u) &&
  dcn41_dp_promote60_push(ov, 2u, 0x1b85u, 0xffffffffu, so->vstartup_lines) &&
  dcn41_dp_promote60_push(ov, 2u, 0x1b86u, 0xffffffffu, (so->vupdate_width_pixels << 16) | so->vupdate_offset_pixels) &&
  dcn41_dp_promote60_push(ov, 2u, 0x1b87u, 0xffffffffu, so->vready_offset_pixels) &&
  dcn41_dp_promote60_push(ov, 2u, 0x1b9fu, 0x00007fffu, pstate) &&
  dcn41_dp_promote60_push(ov, 2u, 0x1b63u, 0xffffffffu, vint2) &&
  dcn41_dp_promote60_push(ov, 2u, 0x0530u, 0x7fff7fffu, (v_blank_start << 16) | fp2) &&
  /* Segment 2: HUBPREQ0 DLG / TTU */
  dcn41_dp_promote60_push(ov, 2u, 0x063bu, 0xffffffffu, (p->dlg_vblank_end << 16) | p->refcyc_h_blank_end) &&
  dcn41_dp_promote60_push(ov, 2u, 0x063cu, 0xffffffffu, p->min_dst_y_next_start) &&
  dcn41_dp_promote60_push(ov, 2u, 0x063du, 0xffffffffu, p->refcyc_per_htotal) &&
  dcn41_dp_promote60_push(ov, 2u, 0x063eu, 0xffffffffu, (p->dst_y_after_scaler << 16) | p->refcyc_x_after_scaler) &&
  dcn41_dp_promote60_push(ov, 2u, 0x063fu, 0xffffffffu, (p->dst_y_prefetch << 24) | p->vratio_prefetch) &&
  dcn41_dp_promote60_push(ov, 2u, 0x0654u, 0xffffffffu, p->ref_freq_to_pix_freq) &&
  dcn41_dp_promote60_push(ov, 2u, 0x0652u, 0xffffffffu, p->refcyc_per_line_delivery_l) &&
  dcn41_dp_promote60_push(ov, 2u, 0x0651u, 0xffffffffu, p->refcyc_per_line_delivery_pre_l) &&
  dcn41_dp_promote60_push(ov, 2u, 0x0621u, 0xffffffffu, (p->qos_level_high_wm << 16) | p->qos_level_low_wm) &&
  dcn41_dp_promote60_push(ov, 2u, 0x0622u, 0xffffffffu, 0xe0000000u | p->min_ttu_vblank) &&
  dcn41_dp_promote60_push(ov, 2u, 0x0623u, 0xffffffffu, 0x08000000u | p->refcyc_per_req_delivery_l) &&
  dcn41_dp_promote60_push(ov, 2u, 0x0624u, 0xffffffffu, p->refcyc_per_req_delivery_pre_l);

 ov->valid = ok;
 return ok;
}

#ifdef __cplusplus
}
#endif
#endif
