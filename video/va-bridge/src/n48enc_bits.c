/* SPDX-License-Identifier: MIT
 * Navi48 hardware encoder, user side: parameter sets and slice header templates (see n48enc_bits.h). */
#include "n48enc_bits.h"
#include <string.h>

/* ---- RBSP writer (bytes, emulation prevention) ---- */
struct bw { uint8_t *p; size_t cap, n; uint32_t acc; unsigned bits, zeros; int bad; };
static void bw_raw(struct bw *w, uint8_t b) { if (w->n < w->cap) w->p[w->n++] = b; else w->bad = 1; }
static void bw_byte(struct bw *w, uint8_t b) {
    if (w->zeros >= 2 && b <= 3) { bw_raw(w, 3); w->zeros = 0; }
    bw_raw(w, b);
    w->zeros = b ? 0 : w->zeros + 1;
}
static void bw_u(struct bw *w, unsigned n, uint32_t v) {
    for (int i = (int)n - 1; i >= 0; i--) {
        w->acc = (w->acc << 1) | ((v >> i) & 1u);
        if (++w->bits == 8) { bw_byte(w, (uint8_t)w->acc); w->acc = 0; w->bits = 0; }
    }
}
static void bw_ue(struct bw *w, uint32_t v) {
    unsigned n = 0;
    for (uint32_t x = v + 1; x; x >>= 1) n++;
    if (n > 1) bw_u(w, n - 1, 0);
    bw_u(w, n, v + 1);
}
static void bw_se(struct bw *w, int32_t v) { bw_ue(w, v > 0 ? (uint32_t)v * 2u - 1u : (uint32_t)(-v) * 2u); }
static size_t bw_end(struct bw *w) {
    bw_u(w, 1, 1);
    while (w->bits) bw_u(w, 1, 0);
    return w->bad ? 0 : w->n;
}

/* ---- sizes, levels ---- */
static int hevc(const struct n48e_stream *s) { return s->codec == N48V_CODEC_HEVC_ENC; }
uint32_t n48e_coded_width(const struct n48e_stream *s) { const uint32_t a = hevc(s) ? 64u : 16u; return (s->width + a - 1u) & ~(a - 1u); }
uint32_t n48e_coded_height(const struct n48e_stream *s) { return (s->height + 15u) & ~15u; }
static uint32_t rate(const struct n48e_stream *s) { return s->fps_num && s->fps_den ? (s->fps_num + s->fps_den - 1u) / s->fps_den : 30u; }
static uint32_t h264_level(const struct n48e_stream *s) {
    static const struct { uint32_t level, frame, per_second; } t[] = {
        {30, 1620, 40500}, {31, 3600, 108000}, {32, 5120, 216000}, {40, 8192, 245760}, {42, 8704, 522240},
        {50, 22080, 589824}, {51, 36864, 983040}, {52, 36864, 2073600}};
    const uint32_t mbs = (n48e_coded_width(s) / 16u) * (n48e_coded_height(s) / 16u);
    const uint64_t per_second = (uint64_t)mbs * rate(s);
    for (unsigned i = 0; i < sizeof t / sizeof *t; i++) if (mbs <= t[i].frame && per_second <= t[i].per_second) return t[i].level;
    return 52;
}
static uint32_t hevc_level(const struct n48e_stream *s) {
    static const struct { uint32_t level, picture; uint64_t per_second; } t[] = {
        {93, 983040, 33177600}, {120, 2228224, 66846720}, {123, 2228224, 133693440}, {150, 8912896, 267386880},
        {153, 8912896, 534773760}, {156, 8912896, 1069547520}};
    const uint32_t picture = n48e_coded_width(s) * n48e_coded_height(s);
    const uint64_t per_second = (uint64_t)picture * rate(s);
    for (unsigned i = 0; i < sizeof t / sizeof *t; i++) if (picture <= t[i].picture && per_second <= t[i].per_second) return t[i].level;
    return 156;
}
static int h264_level_ok(uint32_t v) {
    switch (v) { case 10: case 11: case 12: case 13: case 20: case 21: case 22: case 30: case 31: case 32: case 40: case 41: case 42:
                 case 50: case 51: case 52: return 1; default: return 0; }
}
void n48e_stream_defaults(struct n48e_stream *s) {
    if (hevc(s)) {
        if (s->profile != 2) s->profile = 1;
        if (!s->level) s->level = hevc_level(s);
    } else {
        if (s->profile != 66 && s->profile != 77) s->profile = 100;
        if (!h264_level_ok(s->level) || s->level < h264_level(s)) s->level = h264_level(s);
    }
}
void n48e_create(const struct n48e_stream *s, struct n48v_create *c) {
    memset(c, 0, sizeof *c);
    c->version = 1; c->codec = s->codec; c->width = s->width; c->height = s->height;
    c->profile = s->profile; c->level = hevc(s) ? 0 : s->level; c->max_dpb = 1;
}

/* ---- video usability information shared by both codecs ---- */
static void vui_head(struct bw *w, const struct n48e_stream *s) {
    const int sar = s->sar_w && s->sar_h;
    bw_u(w, 1, sar);
    if (sar) {
        if (s->sar_w == s->sar_h) bw_u(w, 8, 1);
        else { bw_u(w, 8, 255); bw_u(w, 16, s->sar_w); bw_u(w, 16, s->sar_h); }
    }
    bw_u(w, 1, 0);                       /* overscan_info_present_flag */
    bw_u(w, 1, s->colour);               /* video_signal_type_present_flag */
    if (s->colour) {
        /* video_format 5 (unspecified), video_full_range_flag, colour_description_present_flag. The description is written
         * when at least one of the three values is known (0 = not known; 2 = "unspecified" stands in for a missing one):
         * a full-range stream with no known primaries still has to say that it is full range. */
        const int described = s->primaries || s->transfer || s->matrix;
        bw_u(w, 3, 5); bw_u(w, 1, s->full_range); bw_u(w, 1, described);
        if (described) {
            bw_u(w, 8, s->primaries ? s->primaries : 2); bw_u(w, 8, s->transfer ? s->transfer : 2); bw_u(w, 8, s->matrix ? s->matrix : 2);
        }
    }
    bw_u(w, 1, 0);                       /* chroma_loc_info_present_flag */
}

/* ---- H.264 ---- */
size_t n48e_h264_sps(const struct n48e_stream *s, uint8_t *out, size_t cap) {
    struct bw w = {out, cap, 0, 0, 0, 0, 0};
    const uint32_t cw = n48e_coded_width(s), ch = n48e_coded_height(s);
    bw_raw(&w, s->ref_idc_one ? 0x27 : 0x67);
    bw_u(&w, 8, s->profile);
    bw_u(&w, 8, s->profile == 66 ? 0xc0 : s->profile == 77 ? 0x40 : 0);
    bw_u(&w, 8, s->level);
    bw_ue(&w, 0);                        /* seq_parameter_set_id */
    if (s->profile == 100) { bw_ue(&w, 1); bw_ue(&w, 0); bw_ue(&w, 0); bw_u(&w, 1, 0); bw_u(&w, 1, 0); }
    bw_ue(&w, 4);                        /* log2_max_frame_num_minus4: frame_num has 8 bits */
    bw_ue(&w, 2);                        /* pic_order_cnt_type: output order = decoding order */
    bw_ue(&w, 1);                        /* max_num_ref_frames */
    bw_u(&w, 1, 0);                      /* gaps_in_frame_num_value_allowed_flag */
    bw_ue(&w, cw / 16u - 1u); bw_ue(&w, ch / 16u - 1u);
    bw_u(&w, 1, 1);                      /* frame_mbs_only_flag */
    bw_u(&w, 1, 1);                      /* direct_8x8_inference_flag */
    const int crop = cw != s->width || ch != s->height;
    bw_u(&w, 1, crop);
    if (crop) { bw_ue(&w, 0); bw_ue(&w, (cw - s->width) / 2u); bw_ue(&w, 0); bw_ue(&w, (ch - s->height) / 2u); }
    bw_u(&w, 1, 1);                      /* vui_parameters_present_flag */
    vui_head(&w, s);
    const int timing = s->fps_num && s->fps_den;
    bw_u(&w, 1, timing);
    if (timing) { bw_u(&w, 32, s->fps_den); bw_u(&w, 32, s->fps_num * 2u); bw_u(&w, 1, 0); }
    bw_u(&w, 1, 0); bw_u(&w, 1, 0);      /* nal / vcl hrd parameters */
    bw_u(&w, 1, 0);                      /* pic_struct_present_flag */
    bw_u(&w, 1, 1);                      /* bitstream_restriction_flag: no reordering, one reference */
    bw_u(&w, 1, 1); bw_ue(&w, 0); bw_ue(&w, 0); bw_ue(&w, 16); bw_ue(&w, 16); bw_ue(&w, 0); bw_ue(&w, 1);
    return bw_end(&w);
}
size_t n48e_h264_pps(const struct n48e_stream *s, uint8_t *out, size_t cap) {
    struct bw w = {out, cap, 0, 0, 0, 0, 0};
    bw_raw(&w, s->ref_idc_one ? 0x28 : 0x68);
    bw_ue(&w, 0); bw_ue(&w, 0);
    bw_u(&w, 1, s->profile != 66);       /* entropy_coding_mode_flag */
    bw_u(&w, 1, 0);                      /* bottom_field_pic_order_in_frame_present_flag */
    bw_ue(&w, 0);                        /* num_slice_groups_minus1 */
    bw_ue(&w, 0); bw_ue(&w, 0);          /* num_ref_idx_l0 / l1_default_active_minus1 */
    bw_u(&w, 1, 0); bw_u(&w, 2, 0);      /* weighted prediction */
    bw_se(&w, 0); bw_se(&w, 0); bw_se(&w, 0);   /* pic_init_qp, pic_init_qs, chroma_qp_index_offset */
    bw_u(&w, 1, 1);                      /* deblocking_filter_control_present_flag */
    bw_u(&w, 1, 0);                      /* constrained_intra_pred_flag */
    bw_u(&w, 1, 0);                      /* redundant_pic_cnt_present_flag */
    if (s->profile == 100) { bw_u(&w, 1, 1); bw_u(&w, 1, 0); bw_se(&w, 0); }
    return bw_end(&w);
}

/* ---- HEVC ---- */
static void hevc_ptl(struct bw *w, const struct n48e_stream *s) {
    bw_u(w, 2, 0); bw_u(w, 1, 0); bw_u(w, 5, s->profile);
    for (unsigned j = 0; j < 32; j++) bw_u(w, 1, j == 2 || (s->profile == 1 && j == 1));
    bw_u(w, 1, 1); bw_u(w, 1, 0); bw_u(w, 1, 0); bw_u(w, 1, 1);   /* progressive, not interlaced, packing allowed, frames only */
    bw_u(w, 32, 0); bw_u(w, 11, 0);      /* 43 reserved bits */
    bw_u(w, 1, 0);
    bw_u(w, 8, s->level);
}
size_t n48e_hevc_vps(const struct n48e_stream *s, uint8_t *out, size_t cap) {
    struct bw w = {out, cap, 0, 0, 0, 0, 0};
    bw_raw(&w, 0x40); bw_raw(&w, 0x01);
    bw_u(&w, 4, 0); bw_u(&w, 1, 1); bw_u(&w, 1, 1); bw_u(&w, 6, 0); bw_u(&w, 3, 0); bw_u(&w, 1, 1); bw_u(&w, 16, 0xffff);
    hevc_ptl(&w, s);
    bw_u(&w, 1, 1); bw_ue(&w, 1); bw_ue(&w, 0); bw_ue(&w, 0);   /* ordering info: 2 pictures, no reordering */
    bw_u(&w, 6, 0); bw_ue(&w, 0);        /* vps_max_layer_id, vps_num_layer_sets_minus1 */
    bw_u(&w, 1, 0);                      /* vps_timing_info_present_flag */
    bw_u(&w, 1, 0);                      /* vps_extension_flag */
    return bw_end(&w);
}
size_t n48e_hevc_sps(const struct n48e_stream *s, uint8_t *out, size_t cap) {
    struct bw w = {out, cap, 0, 0, 0, 0, 0};
    const uint32_t cw = n48e_coded_width(s), ch = n48e_coded_height(s), depth = s->profile == 2 ? 2u : 0u;
    bw_raw(&w, 0x42); bw_raw(&w, 0x01);
    bw_u(&w, 4, 0); bw_u(&w, 3, 0); bw_u(&w, 1, 1);
    hevc_ptl(&w, s);
    bw_ue(&w, 0);                        /* sps_seq_parameter_set_id */
    bw_ue(&w, 1);                        /* chroma_format_idc 4:2:0 */
    bw_ue(&w, cw); bw_ue(&w, ch);
    const int crop = cw != s->width || ch != s->height;
    bw_u(&w, 1, crop);
    if (crop) { bw_ue(&w, 0); bw_ue(&w, (cw - s->width) / 2u); bw_ue(&w, 0); bw_ue(&w, (ch - s->height) / 2u); }
    bw_ue(&w, depth); bw_ue(&w, depth);
    bw_ue(&w, 4);                        /* log2_max_pic_order_cnt_lsb_minus4: 8 bits */
    bw_u(&w, 1, 1); bw_ue(&w, 1); bw_ue(&w, 0); bw_ue(&w, 0);
    bw_ue(&w, 0); bw_ue(&w, 3);          /* coding blocks 8 .. 64 */
    bw_ue(&w, 0); bw_ue(&w, 3);          /* transform blocks 4 .. 32 */
    bw_ue(&w, 4); bw_ue(&w, 4);          /* max_transform_hierarchy_depth_inter / intra */
    bw_u(&w, 1, 0);                      /* scaling_list_enabled_flag */
    bw_u(&w, 1, 1);                      /* amp_enabled_flag */
    bw_u(&w, 1, s->sao);                 /* sample_adaptive_offset_enabled_flag */
    bw_u(&w, 1, 0);                      /* pcm_enabled_flag */
    bw_ue(&w, 1);                        /* num_short_term_ref_pic_sets: one set = the previous picture */
    bw_ue(&w, 1); bw_ue(&w, 0); bw_ue(&w, 0); bw_u(&w, 1, 1);
    bw_u(&w, 1, 0);                      /* long_term_ref_pics_present_flag */
    bw_u(&w, 1, 0);                      /* sps_temporal_mvp_enabled_flag */
    bw_u(&w, 1, 1);                      /* strong_intra_smoothing_enabled_flag */
    bw_u(&w, 1, 1);                      /* vui_parameters_present_flag */
    vui_head(&w, s);
    bw_u(&w, 1, 0); bw_u(&w, 1, 0); bw_u(&w, 1, 0);   /* neutral chroma, field_seq, frame_field_info */
    bw_u(&w, 1, 0);                      /* default_display_window_flag */
    const int timing = s->fps_num && s->fps_den;
    bw_u(&w, 1, timing);
    if (timing) { bw_u(&w, 32, s->fps_den); bw_u(&w, 32, s->fps_num); bw_u(&w, 1, 0); bw_u(&w, 1, 0); }
    bw_u(&w, 1, 0);                      /* bitstream_restriction_flag */
    bw_u(&w, 1, 0);                      /* sps_extension_present_flag */
    return bw_end(&w);
}
size_t n48e_hevc_pps(const struct n48e_stream *s, uint8_t *out, size_t cap) {
    (void)s;
    struct bw w = {out, cap, 0, 0, 0, 0, 0};
    bw_raw(&w, 0x44); bw_raw(&w, 0x01);
    bw_ue(&w, 0); bw_ue(&w, 0);
    bw_u(&w, 1, 1);                      /* dependent_slice_segments_enabled_flag (the firmware's slice-segment syntax) */
    bw_u(&w, 1, 0);                      /* output_flag_present_flag */
    bw_u(&w, 3, 0);                      /* num_extra_slice_header_bits */
    bw_u(&w, 1, 0);                      /* sign_data_hiding_enabled_flag */
    bw_u(&w, 1, 0);                      /* cabac_init_present_flag */
    bw_ue(&w, 0); bw_ue(&w, 0);
    bw_se(&w, 0);                        /* init_qp_minus26 */
    bw_u(&w, 1, 0);                      /* constrained_intra_pred_flag */
    bw_u(&w, 1, 0);                      /* transform_skip_enabled_flag */
    bw_u(&w, 1, 1); bw_ue(&w, 0);        /* cu_qp_delta_enabled_flag, diff_cu_qp_delta_depth */
    bw_se(&w, 0); bw_se(&w, 0);          /* pps_cb_qp_offset, pps_cr_qp_offset */
    bw_u(&w, 1, 0);                      /* pps_slice_chroma_qp_offsets_present_flag */
    bw_u(&w, 1, 0); bw_u(&w, 1, 0);      /* weighted prediction */
    bw_u(&w, 1, 0);                      /* transquant_bypass_enabled_flag */
    bw_u(&w, 1, 0); bw_u(&w, 1, 0);      /* tiles, entropy_coding_sync */
    bw_u(&w, 1, 0);                      /* pps_loop_filter_across_slices_enabled_flag */
    bw_u(&w, 1, 0);                      /* deblocking_filter_control_present_flag */
    bw_u(&w, 1, 0);                      /* pps_scaling_list_data_present_flag */
    bw_u(&w, 1, 0);                      /* lists_modification_present_flag */
    bw_ue(&w, 0);                        /* log2_parallel_merge_level_minus2 */
    bw_u(&w, 1, 0);                      /* slice_segment_header_extension_present_flag */
    bw_u(&w, 1, 0);                      /* pps_extension_present_flag */
    return bw_end(&w);
}

/* ---- slice header templates (Mesa radv_enc_code_fixed_bits / radv_enc_flush_headers: a big-endian bit string in
 * dwords, every copy segment starts on a dword) ---- */
struct tw { uint32_t *w; unsigned cdw, byte, held, out, copied, n; uint32_t shifter; uint32_t (*inst)[2]; };
static void tw_byte(struct tw *t, uint8_t b) {
    if (t->cdw >= 16) return;
    if (!t->byte) t->w[t->cdw] = 0;
    t->w[t->cdw] |= (uint32_t)b << (24 - 8 * t->byte);
    if (++t->byte >= 4) { t->byte = 0; t->cdw++; }
}
static void tw_u(struct tw *t, unsigned n, uint32_t value) {
    while (n) {
        uint32_t v = value & (0xffffffffu >> (32 - n));
        const unsigned k = n > 32 - t->held ? 32 - t->held : n;
        if (k < n) v >>= n - k;
        t->shifter |= v << (32 - t->held - k);
        n -= k; t->held += k;
        while (t->held >= 8) { tw_byte(t, (uint8_t)(t->shifter >> 24)); t->shifter <<= 8; t->held -= 8; t->out += 8; }
    }
}
static void tw_ue(struct tw *t, uint32_t v) {
    unsigned n = 0;
    for (uint32_t x = v + 1; x; x >>= 1) n++;
    if (n > 1) tw_u(t, n - 1, 0);
    tw_u(t, n, v + 1);
}
static void tw_se(struct tw *t, int32_t v) { tw_ue(t, v > 0 ? (uint32_t)v * 2u - 1u : (uint32_t)(-v) * 2u); }
static void tw_inst(struct tw *t, uint32_t code) { if (t->n < 16) { t->inst[t->n][0] = code; t->inst[t->n][1] = 0; t->n++; } }
/* End the current run of template bits (if any) as one copy instruction. */
static void tw_copy(struct tw *t) {
    if (t->held) { tw_byte(t, (uint8_t)(t->shifter >> 24)); t->out += t->held; t->shifter = 0; t->held = 0; }
    if (t->byte) { t->cdw++; t->byte = 0; }
    if (t->out == t->copied) return;
    if (t->n < 16) { t->inst[t->n][0] = 1; t->inst[t->n][1] = t->out - t->copied; t->n++; }
    t->copied = t->out;
}
void n48e_picture(const struct n48e_stream *s, uint32_t index, uint32_t key_count, struct n48v_encode *e) {
    memset(e->header, 0, sizeof e->header); memset(e->inst, 0, sizeof e->inst);
    memset(e->misc, 0, sizeof e->misc); memset(e->deblock, 0, sizeof e->deblock);
    struct tw t = {e->header, 0, 0, 0, 0, 0, 0, 0, e->inst};
    const int key = !index;
    if (!hevc(s)) {
        const int cabac = s->profile != 66;
        tw_u(&t, 8, s->ref_idc_one ? (key ? 0x25 : 0x21) : (key ? 0x65 : 0x41)); tw_copy(&t);
        tw_inst(&t, 0x00020000u);            /* first_mb_in_slice */
        tw_ue(&t, key ? 7 : 5);              /* slice_type: every slice of the picture I / P */
        tw_ue(&t, 0);                        /* pic_parameter_set_id */
        tw_u(&t, 8, index & 255u);           /* frame_num */
        if (key) tw_ue(&t, key_count & 0xffffu);   /* idr_pic_id */
        if (!key) { tw_u(&t, 1, 0); tw_u(&t, 1, 0); }   /* num_ref_idx_active_override_flag, ref_pic_list_modification_flag_l0 */
        if (key) { tw_u(&t, 1, 0); tw_u(&t, 1, 0); }    /* no_output_of_prior_pics_flag, long_term_reference_flag */
        else tw_u(&t, 1, 0);                 /* adaptive_ref_pic_marking_mode_flag */
        if (!key && cabac) tw_ue(&t, 0);     /* cabac_init_idc */
        tw_copy(&t);
        tw_inst(&t, 0x00020001u);            /* slice_qp_delta */
        tw_ue(&t, 0); tw_se(&t, 0); tw_se(&t, 0);   /* disable_deblocking_filter_idc, alpha / beta offsets */
        tw_copy(&t);
        tw_inst(&t, 0);
        e->misc[1] = (uint32_t)cabac; e->misc[3] = s->profile == 100; e->misc[4] = 1; e->misc[5] = 1;
        e->poc = index * 2u;
    } else {
        tw_u(&t, 1, 0); tw_u(&t, 6, key ? 19 : 1); tw_u(&t, 6, 0); tw_u(&t, 3, 1); tw_copy(&t);
        tw_inst(&t, 0x00010001u);            /* first_slice_segment_in_pic_flag */
        if (key) tw_u(&t, 1, 0);             /* no_output_of_prior_pics_flag */
        tw_ue(&t, 0);                        /* slice_pic_parameter_set_id */
        tw_copy(&t);
        tw_inst(&t, 0x00010002u);            /* slice segment address / dependent flag */
        tw_inst(&t, 0x00010000u);            /* end of what a dependent slice segment carries */
        tw_ue(&t, key ? 2 : 1);              /* slice_type */
        if (!key) { tw_u(&t, 8, index & 255u); tw_u(&t, 1, 1); }   /* slice_pic_order_cnt_lsb, short_term_ref_pic_set_sps_flag */
        if (s->sao) { tw_copy(&t); tw_inst(&t, 0x00010004u); }     /* slice_sao_luma / chroma flags */
        if (!key) { tw_u(&t, 1, 0); tw_ue(&t, 0); }                /* num_ref_idx_active_override_flag, five_minus_max_num_merge_cand */
        tw_copy(&t);
        tw_inst(&t, 0x00010003u);            /* slice_qp_delta */
        tw_inst(&t, 0);
        e->misc[2] = 1; e->misc[5] = 1; e->misc[6] = 1; e->misc[7] = 1; e->misc[8] = 1;
        e->deblock[6] = !s->sao;
        e->poc = index;
    }
}

int n48e_hevc_ext_template(const struct n48e_hevc_ext *h, struct n48v_encode *e) {
    memset(e->header, 0, sizeof e->header); memset(e->inst, 0, sizeof e->inst);
    struct tw t = {e->header, 0, 0, 0, 0, 0, 0, 0, e->inst};
    if (h->slice_type != 1 && h->slice_type != 2) return -1;
    if (h->nal_type > 63 || h->poc_bits < 4 || h->poc_bits > 16 || h->extra_bits > 7) return -1;
    const int idr = h->nal_type == 19 || h->nal_type == 20;
    tw_u(&t, 1, 0); tw_u(&t, 6, h->nal_type); tw_u(&t, 6, 0); tw_u(&t, 3, h->temporal_id_plus1); tw_copy(&t);
    tw_inst(&t, 0x00010001u);                                  /* first_slice_segment_in_pic_flag */
    if (h->nal_type >= 16 && h->nal_type <= 23) tw_u(&t, 1, h->no_output_of_prior_pics);
    tw_ue(&t, h->pps_id);
    tw_copy(&t);
    tw_inst(&t, 0x00010002u);                                  /* dependent flag / slice segment address */
    tw_inst(&t, 0x00010000u);                                  /* end of what a dependent slice segment carries */
    for (uint32_t i = 0; i < h->extra_bits; i++) tw_u(&t, 1, 0);
    tw_ue(&t, h->slice_type);
    if (h->output_flag_present) tw_u(&t, 1, h->pic_output_flag);
    if (!idr) {
        tw_u(&t, h->poc_bits, h->poc_lsb);
        tw_u(&t, 1, h->rps_sps_flag);
        if (!h->rps_sps_flag) {
            if (h->rps_count) tw_u(&t, 1, 0);                  /* inter_ref_pic_set_prediction_flag */
            tw_ue(&t, h->slice_type == 1 ? 1 : 0);             /* num_negative_pics */
            tw_ue(&t, 0);                                      /* num_positive_pics */
            if (h->slice_type == 1) { tw_ue(&t, h->rps_delta_minus1); tw_u(&t, 1, 1); }
        } else if (h->rps_count > 1) {
            unsigned bits = 0;
            while ((1u << bits) < h->rps_count) bits++;
            tw_u(&t, bits, h->rps_idx);
        }
        if (h->lt_present) { if (h->lt_sps_count) tw_ue(&t, 0); tw_ue(&t, 0); }
        if (h->temporal_mvp_enabled) tw_u(&t, 1, h->slice_temporal_mvp);
    }
    if (h->sao_enabled) { tw_copy(&t); tw_inst(&t, 0x00010004u); }   /* slice_sao_luma / chroma flags */
    if (h->slice_type == 1) {
        tw_u(&t, 1, 0);                                        /* num_ref_idx_active_override_flag */
        if (h->cabac_init_present) tw_u(&t, 1, h->cabac_init_flag);
        tw_ue(&t, h->five_minus_max_num_merge_cand);
    }
    tw_copy(&t);
    tw_inst(&t, 0x00010003u);                                  /* slice_qp_delta */
    if (h->chroma_offsets_present) { tw_se(&t, h->cb_qp_offset); tw_se(&t, h->cr_qp_offset); }
    if (h->deblock_override_enabled) {
        tw_u(&t, 1, h->deblock_override);
        if (h->deblock_override) {
            tw_u(&t, 1, h->deblock_disabled);
            if (!h->deblock_disabled) { tw_se(&t, h->beta_offset_div2); tw_se(&t, h->tc_offset_div2); }
        }
    }
    if (h->loop_across_enabled && (!h->deblock_disabled || h->sao_enabled)) {
        if (h->sao_enabled) { tw_copy(&t); tw_inst(&t, 0x00010005u); }   /* the firmware knows its SAO flags */
        else tw_u(&t, 1, h->loop_across_flag);
    }
    tw_copy(&t);
    if (t.n >= 16 || t.cdw > 16) return -1;
    tw_inst(&t, 0);
    return 0;
}

size_t n48e_simulate_header(const struct n48e_stream *s, const struct n48v_encode *e, uint8_t *out, size_t cap) {
    struct bw w = {out, cap, 0, 0, 0, 0, 0};
    unsigned at = 0, first = 1;
    for (unsigned i = 0; i < 16; i++) {
        const uint32_t code = e->inst[i][0], bits = e->inst[i][1];
        if (!code) break;
        if (code == 1) {
            if (first) for (unsigned k = 0; k < bits / 8; k++) bw_raw(&w, (uint8_t)(e->header[at] >> (24 - 8 * k)));   /* NAL header */
            else for (unsigned b = 0; b < bits; b++) bw_u(&w, 1, (e->header[at + b / 32] >> (31 - b % 32)) & 1u);
            first = 0;
            at += (bits + 31) / 32;
        } else if (code == 0x00020000u) bw_ue(&w, 0);
        else if (code == 0x00020001u || code == 0x00010003u) bw_se(&w, 0);
        else if (code == 0x00010001u) bw_u(&w, 1, 1);
        else if (code == 0x00010004u) { bw_u(&w, 1, 1); bw_u(&w, 1, 1); }
    }
    if (!hevc(s) && s->profile != 66) while (w.bits) bw_u(&w, 1, 1);   /* cabac_alignment_one_bit */
    if (hevc(s)) { bw_u(&w, 1, 1); while (w.bits) bw_u(&w, 1, 0); }    /* byte_alignment() */
    for (unsigned i = 0; i < 8; i++) bw_u(&w, 8, 0x80 + i);           /* stand-in slice data */
    return bw_end(&w);
}

size_t n48e_fake_h264(const struct n48e_stream *s, uint32_t index, uint32_t key_count, uint8_t *out, size_t cap) {
    if (hevc(s) || s->profile != 66) return 0;
    struct bw w = {out, cap, 0, 0, 0, 0, 0};
    const int key = !index;
    const uint32_t mbs = (n48e_coded_width(s) / 16u) * (n48e_coded_height(s) / 16u);
    bw_raw(&w, s->ref_idc_one ? (key ? 0x25 : 0x21) : (key ? 0x65 : 0x41));
    bw_ue(&w, 0);                        /* first_mb_in_slice */
    bw_ue(&w, key ? 7 : 5);              /* slice_type */
    bw_ue(&w, 0);                        /* pic_parameter_set_id */
    bw_u(&w, 8, index & 255u);           /* frame_num */
    if (key) { bw_ue(&w, key_count & 0xffffu); bw_u(&w, 1, 0); bw_u(&w, 1, 0); }   /* idr_pic_id, marking */
    else { bw_u(&w, 1, 0); bw_u(&w, 1, 0); bw_u(&w, 1, 0); }                       /* override, list modification, marking */
    bw_se(&w, 0);                        /* slice_qp_delta */
    bw_ue(&w, 1);                        /* disable_deblocking_filter_idc: off */
    if (key) for (uint32_t i = 0; i < mbs; i++) {
        bw_ue(&w, 3);                    /* mb_type I_16x16_2_0_0: DC prediction, no chroma / luma AC residual */
        bw_ue(&w, 0);                    /* intra_chroma_pred_mode DC */
        bw_se(&w, 0);                    /* mb_qp_delta */
        bw_u(&w, 1, 1);                  /* Intra16x16DCLevel: coeff_token for no coefficient (nC 0..1) */
    } else bw_ue(&w, mbs);               /* mb_skip_run: the whole picture */
    return bw_end(&w);
}
