/* SPDX-License-Identifier: MIT
 * AV1 stream state and per-frame request for the Navi48 kernel VCN service (kernel 0.1.91+). See include/av1_stream.h.
 *
 * The OBU and frame header parser (bit reader, sequence header, uncompressed header, tile info, quantization, segmentation,
 * loop filter, CDEF, loop restoration, skip mode, global motion, film grain, tile groups, reference update) is ported from
 * ref-vcn (github.com/wh0ami7/vcn-video-decoders) vcnav1/av1parse.c:
 *   Copyright (c) 2026 DrogaBox (https://github.com/DrogaBox) and Izzy (https://github.com/wh0ami7)
 *   Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated documentation
 *   files (the "Software"), to deal in the Software without restriction ... (MIT License; the full text is in LICENSES/vcn-video-decoders-MIT-LICENSE.txt).
 * Changes here: commit / cancel state (a refused or failed frame leaves no trace), session slots + fences per reference name,
 * refusal of what the service does not decode, the message build (Mesa ac_vcn_dec.c build_av1_msg as radeonsi feeds it,
 * src/gallium/drivers/radeonsi/mm/si_video_dec.c si_dec_av1 + src/gallium/frontends/va/picture_av1.c; Mesa: Copyright 2017 /
 * 2026 Advanced Micro Devices, Inc., SPDX MIT), and spec fixes noted where they are.
 * Section numbers refer to the AV1 Bitstream & Decoding Process Specification.
 */
#include "av1_stream.h"
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

#define NUM_REF 8
#define PRIMARY_REF_NONE 7
enum { KEY_FRAME = 0, INTER_FRAME = 1, INTRA_ONLY_FRAME = 2, SWITCH_FRAME = 3 };
enum { IDENTITY = 0, TRANSLATION = 1, ROTZOOM = 2, AFFINE = 3 };
enum { OBU_SEQUENCE_HEADER = 1, OBU_TEMPORAL_DELIMITER = 2, OBU_FRAME_HEADER = 3, OBU_TILE_GROUP = 4, OBU_METADATA = 5,
       OBU_FRAME = 6, OBU_REDUNDANT_FRAME_HEADER = 7, OBU_TILE_LIST = 8, OBU_PADDING = 15 };
#define MAX_TILES 256u                    /* the message's tile_info[] (Mesa AV1_MAX_NUM_TILES) */
#define MAX_TILE_BYTES (N48V_AV1_SIDE_OFFSET - 256u)

/* ---------------------------------------------------------------- bit reader (4.10) */
typedef struct { const uint8_t *buf; size_t size, pos; bool overrun; } BR;
static int br_bit(BR *b) {
    if ((b->pos >> 3) >= b->size) { b->overrun = true; return 0; }
    int v = (b->buf[b->pos >> 3] >> (7 - (b->pos & 7))) & 1;
    b->pos++;
    return v;
}
static uint32_t f(BR *b, int n) {
    uint32_t x = 0;
    if (n < 0 || n > 32) { b->overrun = true; return 0; }
    for (int i = 0; i < n; i++) x = (x << 1) | (uint32_t)br_bit(b);
    return x;
}
static int su(BR *b, int n) {
    if (n < 1 || n > 31) { b->overrun = true; return 0; }
    int v = (int)f(b, n), signMask = 1 << (n - 1);
    if (v & signMask) v -= 2 * signMask;
    return v;
}
static uint32_t ns(BR *b, uint32_t n) {
    if (n == 0 || n > INT32_MAX) { b->overrun = true; return 0; }
    int w = 0;
    for (uint32_t x = n; x; x >>= 1) w++;
    uint32_t m = (1u << w) - n, v = f(b, w - 1);
    if (v < m) return v;
    return (v << 1) - m + (uint32_t)br_bit(b);
}
static uint32_t uvlc(BR *b) {
    int lz = 0;
    while (!br_bit(b)) if (++lz >= 32 || b->overrun) { b->overrun = true; return UINT32_MAX; }
    return f(b, lz) + ((1u << lz) - 1);
}
static void byte_alignment(BR *b) { while (b->pos & 7) br_bit(b); }
static int leb128(const uint8_t *d, size_t n, uint64_t *out) {
    uint64_t v = 0;
    for (int i = 0; i < 8; i++) {
        if ((size_t)i >= n) return -1;
        v |= (uint64_t)(d[i] & 0x7f) << (i * 7);
        if (!(d[i] & 0x80)) { *out = v; return i + 1; }
    }
    return -1;
}
static int imin(int a, int b) { return a < b ? a : b; }
static int imax(int a, int b) { return a > b ? a : b; }
static int clip3(int lo, int hi, int x) { return x < lo ? lo : (x > hi ? hi : x); }

/* ---------------------------------------------------------------- state */
typedef struct {
    int seq_profile, still_picture, reduced_still_picture_header;
    int timing_info_present_flag, decoder_model_info_present_flag, equal_picture_interval;
    int buffer_removal_time_length_minus_1, frame_presentation_time_length_minus_1;
    int operating_points_cnt_minus_1, operating_point_idc[32], decoder_model_present_for_this_op[32];
    int frame_width_bits_minus_1, frame_height_bits_minus_1, max_frame_width_minus_1, max_frame_height_minus_1;
    int frame_id_numbers_present_flag, delta_frame_id_length_minus_2, additional_frame_id_length_minus_1;
    int use_128x128_superblock, enable_filter_intra, enable_intra_edge_filter;
    int enable_interintra_compound, enable_masked_compound, enable_warped_motion, enable_dual_filter;
    int enable_order_hint, enable_jnt_comp, enable_ref_frame_mvs;
    int seq_choose_screen_content_tools, seq_force_screen_content_tools, seq_choose_integer_mv, seq_force_integer_mv;
    int order_hint_bits_minus_1, OrderHintBits;
    int enable_superres, enable_cdef, enable_restoration;
    int high_bitdepth, twelve_bit, BitDepth, mono_chrome, NumPlanes;
    int color_primaries, transfer_characteristics, matrix_coefficients;
    int color_range, subsampling_x, subsampling_y, chroma_sample_position, separate_uv_delta_q;
    int film_grain_params_present, OperatingPointIdc;
    bool valid;
} Seq;

/* Saved per reference name (7.20), plus where its picture is in the session. */
typedef struct {
    int valid, frame_id, upscaled_width, frame_width, frame_height, render_width, render_height;
    int mi_cols, mi_rows, frame_type, order_hint, saved_order_hints[8], showable;
    int gm_params[8][6], lf_ref_deltas[8], lf_mode_deltas[2];
    int feature_enabled[8][8], feature_data[8][8];
    struct n48_av1_grain film_grain;
    int bit_depth, subsampling_x, subsampling_y;
    int slot;            /* session slot with its picture, -1 = nothing decoded */
    uint64_t fence;      /* fence of the decode that wrote it */
} Ref;

struct state { Seq seq; Ref ref[NUM_REF]; uint64_t fence; };

struct n48_av1 {
    struct state cur, next;
    int pending;
    int sign_bias_spec;
    struct n48_av1_hdr fh;
    int temporal_id, spatial_id;
    /* tiles of the frame being assembled */
    uint8_t *tiles;
    size_t tile_bytes, tile_cap;
    uint32_t tile_off[MAX_TILES], tile_size[MAX_TILES];
    int num_tiles, next_tile;
    const char *why;
    int unsupported, missing;
    /* the frame's request */
    struct n48v_decode req;
    rvcn_dec_message_av1_t msg;
    rvcn_dec_av1_segment_fg_t segfg;
};

#define REFUSE(v, text) ((v)->why = (text), (v)->unsupported = 1)
#define MISSING(v, text) ((v)->why = (text), (v)->missing = 1)

/* ---------------------------------------------------------------- sequence header (5.5) */
static void color_config(BR *b, Seq *s) {
    s->high_bitdepth = (int)f(b, 1);
    s->twelve_bit = 0;
    if (s->seq_profile == 2 && s->high_bitdepth) {
        s->twelve_bit = (int)f(b, 1);
        s->BitDepth = s->twelve_bit ? 12 : 10;
    } else s->BitDepth = s->high_bitdepth ? 10 : 8;
    s->mono_chrome = s->seq_profile == 1 ? 0 : (int)f(b, 1);
    s->NumPlanes = s->mono_chrome ? 1 : 3;
    if (f(b, 1)) { /* color_description_present_flag */
        s->color_primaries = (int)f(b, 8);
        s->transfer_characteristics = (int)f(b, 8);
        s->matrix_coefficients = (int)f(b, 8);
    } else s->color_primaries = s->transfer_characteristics = s->matrix_coefficients = 2;
    if (s->mono_chrome) {
        s->color_range = (int)f(b, 1);
        s->subsampling_x = s->subsampling_y = 1;
        s->chroma_sample_position = 0;
        s->separate_uv_delta_q = 0;
        return;
    } else if (s->color_primaries == 1 && s->transfer_characteristics == 13 && s->matrix_coefficients == 0) {
        s->color_range = 1;
        s->subsampling_x = s->subsampling_y = 0;
    } else {
        s->color_range = (int)f(b, 1);
        if (s->seq_profile == 0) s->subsampling_x = s->subsampling_y = 1;
        else if (s->seq_profile == 1) s->subsampling_x = s->subsampling_y = 0;
        else if (s->BitDepth == 12) {
            s->subsampling_x = (int)f(b, 1);
            s->subsampling_y = s->subsampling_x ? (int)f(b, 1) : 0;
        } else { s->subsampling_x = 1; s->subsampling_y = 0; }
        if (s->subsampling_x && s->subsampling_y) s->chroma_sample_position = (int)f(b, 2);
    }
    s->separate_uv_delta_q = (int)f(b, 1);
}

static int parse_sequence_header(BR *b, Seq *s) {
    memset(s, 0, sizeof *s);
    s->seq_profile = (int)f(b, 3);
    s->still_picture = (int)f(b, 1);
    s->reduced_still_picture_header = (int)f(b, 1);
    int buffer_delay_length_minus_1 = 0;
    if (s->reduced_still_picture_header) {
        f(b, 5); /* seq_level_idx[0] */
    } else {
        s->timing_info_present_flag = (int)f(b, 1);
        if (s->timing_info_present_flag) {
            f(b, 32); f(b, 32);
            s->equal_picture_interval = (int)f(b, 1);
            if (s->equal_picture_interval) uvlc(b);
            s->decoder_model_info_present_flag = (int)f(b, 1);
            if (s->decoder_model_info_present_flag) {
                buffer_delay_length_minus_1 = (int)f(b, 5);
                f(b, 32);
                s->buffer_removal_time_length_minus_1 = (int)f(b, 5);
                s->frame_presentation_time_length_minus_1 = (int)f(b, 5);
            }
        }
        const int initial_display_delay_present_flag = (int)f(b, 1);
        s->operating_points_cnt_minus_1 = (int)f(b, 5);
        for (int i = 0; i <= s->operating_points_cnt_minus_1; i++) {
            s->operating_point_idc[i] = (int)f(b, 12);
            if (f(b, 5) > 7) f(b, 1); /* seq_level_idx, seq_tier */
            if (s->decoder_model_info_present_flag) {
                s->decoder_model_present_for_this_op[i] = (int)f(b, 1);
                if (s->decoder_model_present_for_this_op[i]) {
                    const int n = buffer_delay_length_minus_1 + 1;
                    f(b, n); f(b, n); f(b, 1);
                }
            }
            if (initial_display_delay_present_flag && f(b, 1)) f(b, 4);
        }
    }
    s->OperatingPointIdc = s->operating_point_idc[0]; /* operating point 0 (7.1) */
    s->frame_width_bits_minus_1 = (int)f(b, 4);
    s->frame_height_bits_minus_1 = (int)f(b, 4);
    s->max_frame_width_minus_1 = (int)f(b, s->frame_width_bits_minus_1 + 1);
    s->max_frame_height_minus_1 = (int)f(b, s->frame_height_bits_minus_1 + 1);
    s->frame_id_numbers_present_flag = s->reduced_still_picture_header ? 0 : (int)f(b, 1);
    if (s->frame_id_numbers_present_flag) {
        s->delta_frame_id_length_minus_2 = (int)f(b, 4);
        s->additional_frame_id_length_minus_1 = (int)f(b, 3);
    }
    s->use_128x128_superblock = (int)f(b, 1);
    s->enable_filter_intra = (int)f(b, 1);
    s->enable_intra_edge_filter = (int)f(b, 1);
    if (s->reduced_still_picture_header) {
        s->seq_force_screen_content_tools = 2;
        s->seq_force_integer_mv = 2;
        s->OrderHintBits = 0;
    } else {
        s->enable_interintra_compound = (int)f(b, 1);
        s->enable_masked_compound = (int)f(b, 1);
        s->enable_warped_motion = (int)f(b, 1);
        s->enable_dual_filter = (int)f(b, 1);
        s->enable_order_hint = (int)f(b, 1);
        if (s->enable_order_hint) {
            s->enable_jnt_comp = (int)f(b, 1);
            s->enable_ref_frame_mvs = (int)f(b, 1);
        }
        s->seq_choose_screen_content_tools = (int)f(b, 1);
        s->seq_force_screen_content_tools = s->seq_choose_screen_content_tools ? 2 : (int)f(b, 1);
        if (s->seq_force_screen_content_tools > 0) {
            s->seq_choose_integer_mv = (int)f(b, 1);
            s->seq_force_integer_mv = s->seq_choose_integer_mv ? 2 : (int)f(b, 1);
        } else s->seq_force_integer_mv = 2;
        if (s->enable_order_hint) {
            s->order_hint_bits_minus_1 = (int)f(b, 3);
            s->OrderHintBits = s->order_hint_bits_minus_1 + 1;
        }
    }
    s->enable_superres = (int)f(b, 1);
    s->enable_cdef = (int)f(b, 1);
    s->enable_restoration = (int)f(b, 1);
    color_config(b, s);
    s->film_grain_params_present = (int)f(b, 1);
    s->valid = !b->overrun;
    return s->valid ? 0 : -1;
}

/* ---------------------------------------------------------------- frame header helpers */
static int get_relative_dist(const Seq *s, int a, int b) {
    if (!s->enable_order_hint) return 0;
    int diff = a - b, m = 1 << (s->OrderHintBits - 1);
    return (diff & (m - 1)) - (diff & m);
}
static const int Segmentation_Feature_Bits[8] = {8, 6, 6, 6, 6, 3, 0, 0};
static const int Segmentation_Feature_Signed[8] = {1, 1, 1, 1, 1, 0, 0, 0};
static const int Segmentation_Feature_Max[8] = {255, 63, 63, 63, 63, 7, 0, 0};
static const int Default_Lf_Ref_Deltas[8] = {1, 0, 0, 0, -1, 0, -1, -1};

static void setup_past_independence(struct n48_av1_hdr *h) {
    memset(h->FeatureEnabled, 0, sizeof h->FeatureEnabled);
    memset(h->FeatureData, 0, sizeof h->FeatureData);
    for (int ref = 1; ref <= 7; ref++)
        for (int i = 0; i < 6; i++) h->gm_params[ref][i] = (i % 3 == 2) ? (1 << 16) : 0;
    h->loop_filter_delta_enabled = 1;
    memcpy(h->loop_filter_ref_deltas, Default_Lf_Ref_Deltas, sizeof Default_Lf_Ref_Deltas);
    h->loop_filter_mode_deltas[0] = h->loop_filter_mode_deltas[1] = 0;
}
/* load_previous (7.21): what the frame inherits from primary_ref_frame */
static void load_previous(struct n48_av1 *v, int prevGmParams[8][6]) {
    struct n48_av1_hdr *h = &v->fh;
    const Ref *r = &v->next.ref[h->ref_frame_idx[h->primary_ref_frame]];
    memcpy(prevGmParams, r->gm_params, sizeof r->gm_params);
    memcpy(h->loop_filter_ref_deltas, r->lf_ref_deltas, sizeof r->lf_ref_deltas);
    memcpy(h->loop_filter_mode_deltas, r->lf_mode_deltas, sizeof r->lf_mode_deltas);
    memcpy(h->FeatureEnabled, r->feature_enabled, sizeof r->feature_enabled);
    memcpy(h->FeatureData, r->feature_data, sizeof r->feature_data);
}
static void superres_params(BR *b, struct n48_av1 *v) {
    struct n48_av1_hdr *h = &v->fh;
    h->use_superres = v->next.seq.enable_superres ? (int)f(b, 1) : 0;
    h->SuperresDenom = h->use_superres ? (int)f(b, 3) + 9 : 8;
    h->UpscaledWidth = h->FrameWidth;
    h->FrameWidth = (h->UpscaledWidth * 8 + (h->SuperresDenom / 2)) / h->SuperresDenom;
}
static void compute_image_size(struct n48_av1_hdr *h) {
    h->MiCols = 2 * ((h->FrameWidth + 7) >> 3);
    h->MiRows = 2 * ((h->FrameHeight + 7) >> 3);
}
static void frame_size(BR *b, struct n48_av1 *v) {
    struct n48_av1_hdr *h = &v->fh;
    const Seq *s = &v->next.seq;
    if (h->frame_size_override_flag) {
        h->FrameWidth = (int)f(b, s->frame_width_bits_minus_1 + 1) + 1;
        h->FrameHeight = (int)f(b, s->frame_height_bits_minus_1 + 1) + 1;
    } else {
        h->FrameWidth = s->max_frame_width_minus_1 + 1;
        h->FrameHeight = s->max_frame_height_minus_1 + 1;
    }
    superres_params(b, v);
    compute_image_size(h);
}
static void render_size(BR *b, struct n48_av1_hdr *h) {
    if (f(b, 1)) {
        h->RenderWidth = (int)f(b, 16) + 1;
        h->RenderHeight = (int)f(b, 16) + 1;
    } else {
        h->RenderWidth = h->UpscaledWidth;
        h->RenderHeight = h->FrameHeight;
    }
}
static void frame_size_with_refs(BR *b, struct n48_av1 *v) {
    struct n48_av1_hdr *h = &v->fh;
    int found_ref = 0;
    for (int i = 0; i < 7; i++) {
        found_ref = (int)f(b, 1);
        if (found_ref) {
            const Ref *r = &v->next.ref[h->ref_frame_idx[i]];
            h->UpscaledWidth = r->upscaled_width;
            h->FrameWidth = h->UpscaledWidth;
            h->FrameHeight = r->frame_height;
            h->RenderWidth = r->render_width;
            h->RenderHeight = r->render_height;
            break;
        }
    }
    if (!found_ref) {
        frame_size(b, v);
        render_size(b, h);
    } else {
        superres_params(b, v);
        compute_image_size(h);
    }
}

static int find_latest_backward(const int *shifted, const int *used, int cur) {
    int ref = -1, latest = 0;
    for (int i = 0; i < 8; i++)
        if (!used[i] && shifted[i] >= cur && (ref < 0 || shifted[i] >= latest)) { ref = i; latest = shifted[i]; }
    return ref;
}
static int find_earliest_backward(const int *shifted, const int *used, int cur) {
    int ref = -1, earliest = 0;
    for (int i = 0; i < 8; i++)
        if (!used[i] && shifted[i] >= cur && (ref < 0 || shifted[i] < earliest)) { ref = i; earliest = shifted[i]; }
    return ref;
}
static int find_latest_forward(const int *shifted, const int *used, int cur) {
    int ref = -1, latest = 0;
    for (int i = 0; i < 8; i++)
        if (!used[i] && shifted[i] < cur && (ref < 0 || shifted[i] >= latest)) { ref = i; latest = shifted[i]; }
    return ref;
}
/* 7.8 set_frame_refs */
static void set_frame_refs(struct n48_av1 *v, int last_frame_idx, int gold_frame_idx) {
    struct n48_av1_hdr *h = &v->fh;
    const Seq *s = &v->next.seq;
    for (int i = 0; i < 7; i++) h->ref_frame_idx[i] = -1;
    h->ref_frame_idx[0] = last_frame_idx;
    h->ref_frame_idx[3] = gold_frame_idx;
    int used[8] = {0};
    used[last_frame_idx] = 1;
    used[gold_frame_idx] = 1;
    const int cur = 1 << (s->OrderHintBits - 1);
    int shifted[8];
    for (int i = 0; i < 8; i++) shifted[i] = cur + get_relative_dist(s, v->next.ref[i].order_hint, h->order_hint);
    int ref = find_latest_backward(shifted, used, cur);
    if (ref >= 0) { h->ref_frame_idx[6] = ref; used[ref] = 1; }      /* ALTREF */
    ref = find_earliest_backward(shifted, used, cur);
    if (ref >= 0) { h->ref_frame_idx[4] = ref; used[ref] = 1; }      /* BWDREF */
    ref = find_earliest_backward(shifted, used, cur);
    if (ref >= 0) { h->ref_frame_idx[5] = ref; used[ref] = 1; }      /* ALTREF2 */
    static const int Ref_Frame_List[5] = {2, 3, 5, 6, 7};
    for (int i = 0; i < 5; i++) {
        const int refFrame = Ref_Frame_List[i];
        if (h->ref_frame_idx[refFrame - 1] < 0) {
            ref = find_latest_forward(shifted, used, cur);
            if (ref >= 0) { h->ref_frame_idx[refFrame - 1] = ref; used[ref] = 1; }
        }
    }
    ref = -1;
    int earliest = 0;
    for (int i = 0; i < 8; i++)
        if (ref < 0 || shifted[i] < earliest) { ref = i; earliest = shifted[i]; }
    for (int i = 0; i < 7; i++) if (h->ref_frame_idx[i] < 0) h->ref_frame_idx[i] = ref;
}

static int tile_log2(int blkSize, int target) {
    int k = 0;
    while ((blkSize << k) < target) k++;
    return k;
}
/* 5.9.15 */
static int tile_info(BR *b, struct n48_av1 *v) {
    struct n48_av1_hdr *h = &v->fh;
    const Seq *s = &v->next.seq;
    if (h->MiCols <= 0 || h->MiRows <= 0) return -1;
    const int sbCols = s->use_128x128_superblock ? ((h->MiCols + 31) >> 5) : ((h->MiCols + 15) >> 4);
    const int sbRows = s->use_128x128_superblock ? ((h->MiRows + 31) >> 5) : ((h->MiRows + 15) >> 4);
    const int sbShift = s->use_128x128_superblock ? 5 : 4, sbSize = sbShift + 2;
    const int maxTileWidthSb = 4096 >> sbSize;
    int maxTileAreaSb = (4096 * 2304) >> (2 * sbSize);
    const int minLog2TileCols = tile_log2(maxTileWidthSb, sbCols);
    const int maxLog2TileCols = tile_log2(1, imin(sbCols, 64));
    const int maxLog2TileRows = tile_log2(1, imin(sbRows, 64));
    const int minLog2Tiles = imax(minLog2TileCols, tile_log2(maxTileAreaSb, sbRows * sbCols));
    h->uniform_tile_spacing_flag = (int)f(b, 1);
    if (h->uniform_tile_spacing_flag) {
        h->TileColsLog2 = minLog2TileCols;
        while (h->TileColsLog2 < maxLog2TileCols && f(b, 1)) h->TileColsLog2++;
        const int tileWidthSb = (sbCols + (1 << h->TileColsLog2) - 1) >> h->TileColsLog2;
        int i = 0;
        for (int startSb = 0; startSb < sbCols; startSb += tileWidthSb) {
            if (i >= 64) return -1;
            h->MiColStarts[i++] = startSb << sbShift;
        }
        h->MiColStarts[i] = h->MiCols;
        h->TileCols = i;
        const int minLog2TileRows = imax(minLog2Tiles - h->TileColsLog2, 0);
        h->TileRowsLog2 = minLog2TileRows;
        while (h->TileRowsLog2 < maxLog2TileRows && f(b, 1)) h->TileRowsLog2++;
        const int tileHeightSb = (sbRows + (1 << h->TileRowsLog2) - 1) >> h->TileRowsLog2;
        i = 0;
        for (int startSb = 0; startSb < sbRows; startSb += tileHeightSb) {
            if (i >= 64) return -1;
            h->MiRowStarts[i++] = startSb << sbShift;
        }
        h->MiRowStarts[i] = h->MiRows;
        h->TileRows = i;
    } else {
        int widestTileSb = 0, startSb = 0, i;
        for (i = 0; startSb < sbCols; i++) {
            if (i >= 64) return -1;
            h->MiColStarts[i] = startSb << sbShift;
            const int sizeSb = (int)ns(b, (uint32_t)imin(sbCols - startSb, maxTileWidthSb)) + 1;
            widestTileSb = imax(sizeSb, widestTileSb);
            startSb += sizeSb;
            if (b->overrun) return -1;
        }
        h->MiColStarts[i] = h->MiCols;
        h->TileCols = i;
        h->TileColsLog2 = tile_log2(1, h->TileCols);
        maxTileAreaSb = minLog2Tiles > 0 ? (sbRows * sbCols) >> (minLog2Tiles + 1) : sbRows * sbCols;
        if (widestTileSb <= 0) return -1;
        const int maxTileHeightSb = imax(maxTileAreaSb / widestTileSb, 1);
        startSb = 0;
        for (i = 0; startSb < sbRows; i++) {
            if (i >= 64) return -1;
            h->MiRowStarts[i] = startSb << sbShift;
            startSb += (int)ns(b, (uint32_t)imin(sbRows - startSb, maxTileHeightSb)) + 1;
            if (b->overrun) return -1;
        }
        h->MiRowStarts[i] = h->MiRows;
        h->TileRows = i;
        h->TileRowsLog2 = tile_log2(1, h->TileRows);
    }
    if (h->TileColsLog2 > 0 || h->TileRowsLog2 > 0) {
        h->context_update_tile_id = (int)f(b, h->TileRowsLog2 + h->TileColsLog2);
        h->TileSizeBytes = (int)f(b, 2) + 1;
    } else {
        h->context_update_tile_id = 0;
        h->TileSizeBytes = 4;
    }
    if (h->TileCols < 1 || h->TileRows < 1 || h->context_update_tile_id >= h->TileCols * h->TileRows) return -1;
    return 0;
}

static int read_delta_q(BR *b) { return f(b, 1) ? su(b, 7) : 0; }
static void quantization_params(BR *b, struct n48_av1 *v) {
    struct n48_av1_hdr *h = &v->fh;
    const Seq *s = &v->next.seq;
    h->base_q_idx = (int)f(b, 8);
    h->DeltaQYDc = read_delta_q(b);
    if (s->NumPlanes > 1) {
        h->diff_uv_delta = s->separate_uv_delta_q ? (int)f(b, 1) : 0;
        h->DeltaQUDc = read_delta_q(b);
        h->DeltaQUAc = read_delta_q(b);
        if (h->diff_uv_delta) {
            h->DeltaQVDc = read_delta_q(b);
            h->DeltaQVAc = read_delta_q(b);
        } else {
            h->DeltaQVDc = h->DeltaQUDc;
            h->DeltaQVAc = h->DeltaQUAc;
        }
    } else h->diff_uv_delta = h->DeltaQUDc = h->DeltaQUAc = h->DeltaQVDc = h->DeltaQVAc = 0;
    h->using_qmatrix = (int)f(b, 1);
    if (h->using_qmatrix) {
        h->qm_y = (int)f(b, 4);
        h->qm_u = (int)f(b, 4);
        h->qm_v = s->separate_uv_delta_q ? (int)f(b, 4) : h->qm_u;
    } else h->qm_y = h->qm_u = h->qm_v = 0;
}

static void segmentation_params(BR *b, struct n48_av1 *v) {
    struct n48_av1_hdr *h = &v->fh;
    h->segmentation_enabled = (int)f(b, 1);
    if (h->segmentation_enabled) {
        if (h->primary_ref_frame == PRIMARY_REF_NONE) {
            h->segmentation_update_map = 1;
            h->segmentation_temporal_update = 0;
            h->segmentation_update_data = 1;
        } else {
            h->segmentation_update_map = (int)f(b, 1);
            h->segmentation_temporal_update = h->segmentation_update_map ? (int)f(b, 1) : 0;
            h->segmentation_update_data = (int)f(b, 1);
        }
        if (h->segmentation_update_data) {
            for (int i = 0; i < 8; i++)
                for (int j = 0; j < 8; j++) {
                    int clipped = 0;
                    const int enabled = (int)f(b, 1);
                    h->FeatureEnabled[i][j] = enabled;
                    if (enabled) {
                        const int bits = Segmentation_Feature_Bits[j], limit = Segmentation_Feature_Max[j];
                        if (Segmentation_Feature_Signed[j]) clipped = clip3(-limit, limit, su(b, 1 + bits));
                        else clipped = clip3(0, limit, (int)f(b, bits));
                    }
                    h->FeatureData[i][j] = clipped;
                }
        }
    } else {
        memset(h->FeatureEnabled, 0, sizeof h->FeatureEnabled);
        memset(h->FeatureData, 0, sizeof h->FeatureData);
        h->segmentation_update_map = h->segmentation_temporal_update = h->segmentation_update_data = 0;
    }
}

static int get_qindex(const struct n48_av1_hdr *h, int segmentId) {
    if (h->segmentation_enabled && h->FeatureEnabled[segmentId][0])
        return clip3(0, 255, h->base_q_idx + h->FeatureData[segmentId][0]);
    return h->base_q_idx;
}

static void loop_filter_params(BR *b, struct n48_av1 *v) {
    struct n48_av1_hdr *h = &v->fh;
    if (h->CodedLossless || h->allow_intrabc) {
        h->loop_filter_level[0] = h->loop_filter_level[1] = 0;
        memcpy(h->loop_filter_ref_deltas, Default_Lf_Ref_Deltas, sizeof Default_Lf_Ref_Deltas);
        h->loop_filter_mode_deltas[0] = h->loop_filter_mode_deltas[1] = 0;
        /* not read: CBS (what VA-API callers send) leaves the flags 0 here */
        h->loop_filter_delta_enabled = h->loop_filter_delta_update = 0;
        return;
    }
    h->loop_filter_level[0] = (int)f(b, 6);
    h->loop_filter_level[1] = (int)f(b, 6);
    if (v->next.seq.NumPlanes > 1 && (h->loop_filter_level[0] || h->loop_filter_level[1])) {
        h->loop_filter_level[2] = (int)f(b, 6);
        h->loop_filter_level[3] = (int)f(b, 6);
    }
    h->loop_filter_sharpness = (int)f(b, 3);
    h->loop_filter_delta_enabled = (int)f(b, 1);
    h->loop_filter_delta_update = 0;
    if (h->loop_filter_delta_enabled) {
        h->loop_filter_delta_update = (int)f(b, 1);
        if (h->loop_filter_delta_update) {
            for (int i = 0; i < 8; i++) if (f(b, 1)) h->loop_filter_ref_deltas[i] = su(b, 7);
            for (int i = 0; i < 2; i++) if (f(b, 1)) h->loop_filter_mode_deltas[i] = su(b, 7);
        }
    }
}

static void cdef_params(BR *b, struct n48_av1 *v) {
    struct n48_av1_hdr *h = &v->fh;
    memset(h->cdef_y_pri, 0, sizeof h->cdef_y_pri);
    memset(h->cdef_y_sec, 0, sizeof h->cdef_y_sec);
    memset(h->cdef_uv_pri, 0, sizeof h->cdef_uv_pri);
    memset(h->cdef_uv_sec, 0, sizeof h->cdef_uv_sec);
    if (h->CodedLossless || h->allow_intrabc || !v->next.seq.enable_cdef) {
        h->cdef_bits = 0;
        h->CdefDamping = 3;
        return;
    }
    h->CdefDamping = (int)f(b, 2) + 3;
    h->cdef_bits = (int)f(b, 2);
    for (int i = 0; i < (1 << h->cdef_bits); i++) {
        h->cdef_y_pri[i] = (int)f(b, 4);
        h->cdef_y_sec[i] = (int)f(b, 2); /* coded value (3 means 4): VA-API and the firmware take the coded value */
        if (v->next.seq.NumPlanes > 1) {
            h->cdef_uv_pri[i] = (int)f(b, 4);
            h->cdef_uv_sec[i] = (int)f(b, 2);
        }
    }
}

static void lr_params(BR *b, struct n48_av1 *v) {
    struct n48_av1_hdr *h = &v->fh;
    const Seq *s = &v->next.seq;
    for (int i = 0; i < 3; i++) h->FrameRestorationType[i] = h->LoopRestorationSize[i] = 0;
    h->lr_unit_shift = h->lr_uv_shift = 0;
    if (h->AllLossless || h->allow_intrabc || !s->enable_restoration) return;
    static const int Remap_Lr_Type[4] = {0, 3, 1, 2};
    int usesLr = 0, usesChromaLr = 0;
    for (int i = 0; i < s->NumPlanes; i++) {
        h->FrameRestorationType[i] = Remap_Lr_Type[f(b, 2)];
        if (h->FrameRestorationType[i]) { usesLr = 1; if (i > 0) usesChromaLr = 1; }
    }
    if (usesLr) {
        int lr_unit_shift = (int)f(b, 1);
        if (s->use_128x128_superblock) lr_unit_shift++;
        else if (lr_unit_shift) lr_unit_shift += (int)f(b, 1);
        h->lr_unit_shift = lr_unit_shift;
        h->LoopRestorationSize[0] = 256 >> (2 - lr_unit_shift);
        h->lr_uv_shift = (s->subsampling_x && s->subsampling_y && usesChromaLr) ? (int)f(b, 1) : 0;
        h->LoopRestorationSize[1] = h->LoopRestorationSize[2] = h->LoopRestorationSize[0] >> h->lr_uv_shift;
    }
}

static void skip_mode_params(BR *b, struct n48_av1 *v) {
    struct n48_av1_hdr *h = &v->fh;
    const Seq *s = &v->next.seq;
    int allowed = 0;
    if (!(h->FrameIsIntra || !h->reference_select || !s->enable_order_hint)) {
        int forwardIdx = -1, backwardIdx = -1, forwardHint = 0, backwardHint = 0;
        for (int i = 0; i < 7; i++) {
            const int refHint = v->next.ref[h->ref_frame_idx[i]].order_hint;
            if (get_relative_dist(s, refHint, h->order_hint) < 0) {
                if (forwardIdx < 0 || get_relative_dist(s, refHint, forwardHint) > 0) { forwardIdx = i; forwardHint = refHint; }
            } else if (get_relative_dist(s, refHint, h->order_hint) > 0) {
                if (backwardIdx < 0 || get_relative_dist(s, refHint, backwardHint) < 0) { backwardIdx = i; backwardHint = refHint; }
            }
        }
        if (forwardIdx < 0) allowed = 0;
        else if (backwardIdx >= 0) allowed = 1;
        else {
            int second = -1, secondHint = 0;
            for (int i = 0; i < 7; i++) {
                const int refHint = v->next.ref[h->ref_frame_idx[i]].order_hint;
                if (get_relative_dist(s, refHint, forwardHint) < 0 &&
                    (second < 0 || get_relative_dist(s, refHint, secondHint) > 0)) { second = i; secondHint = refHint; }
            }
            allowed = second >= 0;
        }
    }
    h->skip_mode_present = allowed ? (int)f(b, 1) : 0;
}

static int inverse_recenter(int r, int x) {
    if (x > 2 * r) return x;
    if (x & 1) return r - ((x + 1) >> 1);
    return r + (x >> 1);
}
static int decode_subexp(BR *b, int numSyms) {
    int i = 0, mk = 0;
    const int k = 3;
    for (;;) {
        const int b2 = i ? k + i - 1 : k;
        if (b2 >= 31) { b->overrun = true; return 0; }
        const int a = 1 << b2;
        if (numSyms <= mk + 3 * a) return (int)ns(b, (uint32_t)(numSyms - mk)) + mk;
        if (!f(b, 1)) return (int)f(b, b2) + mk;
        i++;
        mk += a;
        if (b->overrun) return 0;
    }
}
static int decode_unsigned_subexp_with_ref(BR *b, int mx, int r) {
    if (mx <= 0 || r < 0 || r >= mx) { b->overrun = true; return 0; }
    const int x = decode_subexp(b, mx);
    if ((r << 1) <= mx) return inverse_recenter(r, x);
    return mx - 1 - inverse_recenter(mx - 1 - r, x);
}
static void read_global_param(BR *b, struct n48_av1_hdr *h, int prev[8][6], int type, int ref, int idx) {
    int absBits = 12, precBits = 15;
    if (idx < 2) {
        if (type == TRANSLATION) {
            absBits = 9 - !h->allow_high_precision_mv;
            precBits = 3 - !h->allow_high_precision_mv;
        } else { absBits = 12; precBits = 6; }
    }
    const int precDiff = 16 - precBits;
    const int round = (idx % 3) == 2 ? (1 << 16) : 0, sub = (idx % 3) == 2 ? (1 << precBits) : 0;
    const int mx = 1 << absBits;
    const int r = (prev[ref][idx] >> precDiff) - sub;
    /* decode_signed_subexp_with_ref(-mx, mx + 1, r) */
    const int decoded = decode_unsigned_subexp_with_ref(b, 2 * mx + 1, r + mx) - mx;
    h->gm_params[ref][idx] = (int)((unsigned)decoded << precDiff) + round;
}
static void global_motion_params(BR *b, struct n48_av1_hdr *h, int prev[8][6]) {
    for (int ref = 0; ref <= 7; ref++) {
        h->gm_type[ref] = IDENTITY;
        for (int i = 0; i < 6; i++) h->gm_params[ref][i] = (i % 3 == 2) ? (1 << 16) : 0;
    }
    if (h->FrameIsIntra) return;
    for (int ref = 1; ref <= 7; ref++) {
        int type = IDENTITY;
        if (f(b, 1)) type = f(b, 1) ? ROTZOOM : (f(b, 1) ? TRANSLATION : AFFINE);
        h->gm_type[ref] = type;
        if (type >= ROTZOOM) {
            read_global_param(b, h, prev, type, ref, 2);
            read_global_param(b, h, prev, type, ref, 3);
            if (type == AFFINE) {
                read_global_param(b, h, prev, type, ref, 4);
                read_global_param(b, h, prev, type, ref, 5);
            } else {
                h->gm_params[ref][4] = -h->gm_params[ref][3];
                h->gm_params[ref][5] = h->gm_params[ref][2];
            }
        }
        if (type >= TRANSLATION) {
            read_global_param(b, h, prev, type, ref, 0);
            read_global_param(b, h, prev, type, ref, 1);
        }
    }
}

/* 5.9.30; returns -1 for a stream that breaks the point rules (the template code divides by the point steps) */
static int film_grain_params(BR *b, struct n48_av1 *v) {
    struct n48_av1_hdr *h = &v->fh;
    const Seq *s = &v->next.seq;
    struct n48_av1_grain *g = &h->film_grain;
    memset(g, 0, sizeof *g);
    if (!s->film_grain_params_present || (!h->show_frame && !h->showable_frame)) return 0;
    g->apply_grain = (int)f(b, 1);
    if (!g->apply_grain) return 0;
    g->grain_seed = (int)f(b, 16);
    g->update_grain = h->frame_type == INTER_FRAME ? (int)f(b, 1) : 1;
    if (!g->update_grain) {
        g->film_grain_params_ref_idx = (int)f(b, 3);
        /* 6.8.20: it must name one of the frame's references */
        int named = 0;
        for (int i = 0; i < 7; i++) named |= h->ref_frame_idx[i] == g->film_grain_params_ref_idx;
        const Ref *r = &v->next.ref[g->film_grain_params_ref_idx];
        if (!named || !r->valid) return -1;
        const int seed = g->grain_seed;
        *g = r->film_grain; /* load_grain_params */
        g->grain_seed = seed;
        return 0;
    }
    g->num_y_points = (int)f(b, 4);
    if (g->num_y_points > 14) return -1;
    for (int i = 0; i < g->num_y_points; i++) {
        g->point_y_value[i] = (int)f(b, 8);
        g->point_y_scaling[i] = (int)f(b, 8);
        if (i && g->point_y_value[i] <= g->point_y_value[i - 1]) return -1;
    }
    g->chroma_scaling_from_luma = s->mono_chrome ? 0 : (int)f(b, 1);
    if (s->mono_chrome || g->chroma_scaling_from_luma || (s->subsampling_x == 1 && s->subsampling_y == 1 && g->num_y_points == 0)) {
        g->num_cb_points = g->num_cr_points = 0;
    } else {
        g->num_cb_points = (int)f(b, 4);
        if (g->num_cb_points > 10) return -1;
        for (int i = 0; i < g->num_cb_points; i++) {
            g->point_cb_value[i] = (int)f(b, 8);
            g->point_cb_scaling[i] = (int)f(b, 8);
            if (i && g->point_cb_value[i] <= g->point_cb_value[i - 1]) return -1;
        }
        g->num_cr_points = (int)f(b, 4);
        if (g->num_cr_points > 10) return -1;
        for (int i = 0; i < g->num_cr_points; i++) {
            g->point_cr_value[i] = (int)f(b, 8);
            g->point_cr_scaling[i] = (int)f(b, 8);
            if (i && g->point_cr_value[i] <= g->point_cr_value[i - 1]) return -1;
        }
    }
    g->grain_scaling_minus_8 = (int)f(b, 2);
    g->ar_coeff_lag = (int)f(b, 2);
    const int numPosLuma = 2 * g->ar_coeff_lag * (g->ar_coeff_lag + 1);
    int numPosChroma = numPosLuma;
    for (int i = 0; i < 24; i++) g->ar_coeffs_y_plus_128[i] = 128;
    for (int i = 0; i < 25; i++) g->ar_coeffs_cb_plus_128[i] = g->ar_coeffs_cr_plus_128[i] = 128;
    if (g->num_y_points) {
        numPosChroma = numPosLuma + 1;
        for (int i = 0; i < numPosLuma; i++) g->ar_coeffs_y_plus_128[i] = (int)f(b, 8);
    }
    if (g->chroma_scaling_from_luma || g->num_cb_points)
        for (int i = 0; i < numPosChroma; i++) g->ar_coeffs_cb_plus_128[i] = (int)f(b, 8);
    if (g->chroma_scaling_from_luma || g->num_cr_points)
        for (int i = 0; i < numPosChroma; i++) g->ar_coeffs_cr_plus_128[i] = (int)f(b, 8);
    g->ar_coeff_shift_minus_6 = (int)f(b, 2);
    g->grain_scale_shift = (int)f(b, 2);
    if (g->num_cb_points) {
        g->cb_mult = (int)f(b, 8);
        g->cb_luma_mult = (int)f(b, 8);
        g->cb_offset = (int)f(b, 9);
    }
    if (g->num_cr_points) {
        g->cr_mult = (int)f(b, 8);
        g->cr_luma_mult = (int)f(b, 8);
        g->cr_offset = (int)f(b, 9);
    }
    g->overlap_flag = (int)f(b, 1);
    g->clip_to_restricted_range = (int)f(b, 1);
    return 0;
}

/* 5.9.2 uncompressed_header: -1 corrupt, 0 parsed (v->unsupported / v->missing may be set) */
static int uncompressed_header(BR *b, struct n48_av1 *v) {
    struct n48_av1_hdr *h = &v->fh;
    const Seq *s = &v->next.seq;
    Ref *ref = v->next.ref;
    memset(h, 0, sizeof *h);
    int idLen = 0;
    if (s->frame_id_numbers_present_flag) idLen = s->additional_frame_id_length_minus_1 + s->delta_frame_id_length_minus_2 + 3;
    const int allFrames = 255;
    if (s->reduced_still_picture_header) {
        h->frame_type = KEY_FRAME;
        h->FrameIsIntra = 1;
        h->show_frame = 1;
    } else {
        h->show_existing_frame = (int)f(b, 1);
        if (h->show_existing_frame) {
            h->frame_to_show_map_idx = (int)f(b, 3);
            if (s->decoder_model_info_present_flag && !s->equal_picture_interval)
                f(b, s->frame_presentation_time_length_minus_1 + 1);
            if (s->frame_id_numbers_present_flag) f(b, idLen); /* display_frame_id */
            const Ref *r = &ref[h->frame_to_show_map_idx];
            h->frame_type = r->frame_type;
            h->refresh_frame_flags = h->frame_type == KEY_FRAME ? allFrames : 0;
            if (s->film_grain_params_present) h->film_grain = r->film_grain; /* load_grain_params */
            h->UpscaledWidth = r->upscaled_width;
            h->FrameWidth = r->frame_width;
            h->FrameHeight = r->frame_height;
            h->RenderWidth = r->render_width;
            h->RenderHeight = r->render_height;
            h->MiCols = r->mi_cols;
            h->MiRows = r->mi_rows;
            h->current_frame_id = r->frame_id;
            h->order_hint = r->order_hint;
            h->show_frame = 1;
            return b->overrun ? -1 : 0;
        }
        h->frame_type = (int)f(b, 2);
        h->FrameIsIntra = h->frame_type == INTRA_ONLY_FRAME || h->frame_type == KEY_FRAME;
        h->show_frame = (int)f(b, 1);
        if (h->show_frame && s->decoder_model_info_present_flag && !s->equal_picture_interval)
            f(b, s->frame_presentation_time_length_minus_1 + 1);
        h->showable_frame = h->show_frame ? h->frame_type != KEY_FRAME : (int)f(b, 1);
        h->error_resilient_mode = (h->frame_type == SWITCH_FRAME || (h->frame_type == KEY_FRAME && h->show_frame)) ? 1 : (int)f(b, 1);
    }
    if (h->frame_type == KEY_FRAME && h->show_frame) {
        for (int i = 0; i < NUM_REF; i++) { ref[i].valid = 0; ref[i].order_hint = 0; }
        for (int i = 0; i < 7; i++) h->OrderHints[1 + i] = 0;
    }
    h->disable_cdf_update = (int)f(b, 1);
    h->allow_screen_content_tools = s->seq_force_screen_content_tools == 2 ? (int)f(b, 1) : s->seq_force_screen_content_tools;
    if (h->allow_screen_content_tools)
        h->force_integer_mv = s->seq_force_integer_mv == 2 ? (int)f(b, 1) : s->seq_force_integer_mv;
    else h->force_integer_mv = 0;
    if (h->FrameIsIntra) h->force_integer_mv = 1;
    if (s->frame_id_numbers_present_flag) {
        h->current_frame_id = (int)f(b, idLen);
        /* mark_ref_frames (7.5) */
        const int diffLen = s->delta_frame_id_length_minus_2 + 2;
        for (int i = 0; i < NUM_REF; i++) {
            if (h->frame_type == KEY_FRAME && h->show_frame) continue;
            if (h->current_frame_id > (1 << diffLen)) {
                if (ref[i].frame_id > h->current_frame_id || ref[i].frame_id < (h->current_frame_id - (1 << diffLen)))
                    ref[i].valid = 0;
            } else if (ref[i].frame_id > h->current_frame_id &&
                       ref[i].frame_id < ((1 << idLen) + h->current_frame_id - (1 << diffLen))) ref[i].valid = 0;
        }
    }
    if (h->frame_type == SWITCH_FRAME) h->frame_size_override_flag = 1;
    else if (s->reduced_still_picture_header) h->frame_size_override_flag = 0;
    else h->frame_size_override_flag = (int)f(b, 1);
    h->order_hint = (int)f(b, s->OrderHintBits);
    h->primary_ref_frame = (h->FrameIsIntra || h->error_resilient_mode) ? PRIMARY_REF_NONE : (int)f(b, 3);
    if (s->decoder_model_info_present_flag && f(b, 1)) { /* buffer_removal_time_present_flag */
        for (int op = 0; op <= s->operating_points_cnt_minus_1; op++)
            if (s->decoder_model_present_for_this_op[op]) {
                const int idc = s->operating_point_idc[op];
                const int inT = (idc >> v->temporal_id) & 1, inS = (idc >> (v->spatial_id + 8)) & 1;
                if (idc == 0 || (inT && inS)) f(b, s->buffer_removal_time_length_minus_1 + 1);
            }
    }
    h->refresh_frame_flags = (h->frame_type == SWITCH_FRAME || (h->frame_type == KEY_FRAME && h->show_frame)) ? allFrames : (int)f(b, 8);
    if (h->frame_type == INTRA_ONLY_FRAME && h->refresh_frame_flags == allFrames) return -1; /* 5.9.2 requirement */
    if ((!h->FrameIsIntra || h->refresh_frame_flags != allFrames) && h->error_resilient_mode && s->enable_order_hint)
        for (int i = 0; i < NUM_REF; i++) {
            const int ref_order_hint = (int)f(b, s->OrderHintBits);
            if (ref_order_hint != ref[i].order_hint || !ref[i].valid) {
                /* 7.20: the decoder would make a blank frame here (lost references); this service has none: the name
                 * holds nothing, and a frame that uses it is refused as missing a reference */
                ref[i].valid = 0;
                ref[i].order_hint = ref_order_hint;
                ref[i].slot = -1;
            }
        }
    if (h->FrameIsIntra) {
        frame_size(b, v);
        render_size(b, h);
        if (h->allow_screen_content_tools && h->UpscaledWidth == h->FrameWidth) h->allow_intrabc = (int)f(b, 1);
    } else {
        if (s->enable_order_hint && (h->frame_refs_short_signaling = (int)f(b, 1))) {
            const int last = (int)f(b, 3), gold = (int)f(b, 3);
            set_frame_refs(v, last, gold);
        }
        for (int i = 0; i < 7; i++) {
            if (!h->frame_refs_short_signaling) h->ref_frame_idx[i] = (int)f(b, 3);
            if (s->frame_id_numbers_present_flag) f(b, s->delta_frame_id_length_minus_2 + 2);
        }
        /* every reference of an inter frame must hold a decoded picture (5.9.2 / 7.20) */
        for (int i = 0; i < 7; i++) {
            const Ref *r = &ref[h->ref_frame_idx[i]];
            if (!r->valid || r->slot < 0) { MISSING(v, "reference never decoded"); return b->overrun ? -1 : 0; }
        }
        if (h->frame_size_override_flag && !h->error_resilient_mode) frame_size_with_refs(b, v);
        else { frame_size(b, v); render_size(b, h); }
        h->allow_high_precision_mv = h->force_integer_mv ? 0 : (int)f(b, 1);
        h->is_filter_switchable = (int)f(b, 1);
        h->interpolation_filter = h->is_filter_switchable ? 4 : (int)f(b, 2);
        h->is_motion_mode_switchable = (int)f(b, 1);
        h->use_ref_frame_mvs = (h->error_resilient_mode || !s->enable_ref_frame_mvs) ? 0 : (int)f(b, 1);
        for (int i = 0; i < 7; i++) {
            const int hint = ref[h->ref_frame_idx[i]].order_hint;
            h->OrderHints[1 + i] = hint;
            h->RefFrameSignBias[1 + i] = s->enable_order_hint ? (get_relative_dist(s, hint, h->order_hint) > 0) : 0;
        }
    }
    h->disable_frame_end_update_cdf = (s->reduced_still_picture_header || h->disable_cdf_update) ? 1 : (int)f(b, 1);
    int prevGmParams[8][6];
    if (h->primary_ref_frame == PRIMARY_REF_NONE) {
        setup_past_independence(h);
        memcpy(prevGmParams, h->gm_params, sizeof prevGmParams);
    } else load_previous(v, prevGmParams);
    if (tile_info(b, v)) return -1;
    quantization_params(b, v);
    segmentation_params(b, v);
    if (h->base_q_idx > 0) h->delta_q_present = (int)f(b, 1);
    if (h->delta_q_present) h->delta_q_res = (int)f(b, 2);
    if (h->delta_q_present) {
        if (!h->allow_intrabc) h->delta_lf_present = (int)f(b, 1);
        if (h->delta_lf_present) {
            h->delta_lf_res = (int)f(b, 2);
            h->delta_lf_multi = (int)f(b, 1);
        }
    }
    h->CodedLossless = 1;
    for (int seg = 0; seg < 8; seg++) {
        const int q = get_qindex(h, seg);
        if (!(q == 0 && !h->DeltaQYDc && !h->DeltaQUAc && !h->DeltaQUDc && !h->DeltaQVAc && !h->DeltaQVDc)) h->CodedLossless = 0;
    }
    h->AllLossless = h->CodedLossless && h->FrameWidth == h->UpscaledWidth;
    loop_filter_params(b, v);
    cdef_params(b, v);
    lr_params(b, v);
    h->TxMode = h->CodedLossless ? 0 : (f(b, 1) ? 2 : 1);
    h->reference_select = h->FrameIsIntra ? 0 : (int)f(b, 1);
    skip_mode_params(b, v);
    h->allow_warped_motion = (h->FrameIsIntra || h->error_resilient_mode || !s->enable_warped_motion) ? 0 : (int)f(b, 1);
    h->reduced_tx_set = (int)f(b, 1);
    global_motion_params(b, h, prevGmParams);
    if (film_grain_params(b, v)) return -1;
    return b->overrun ? -1 : 0;
}

/* 7.20 reference frame update for a decoded frame */
static void reference_update(struct n48_av1 *v, int slot, uint64_t fence) {
    const struct n48_av1_hdr *h = &v->fh;
    const Seq *s = &v->next.seq;
    for (int i = 0; i < NUM_REF; i++) {
        if (!((h->refresh_frame_flags >> i) & 1)) continue;
        Ref *r = &v->next.ref[i];
        r->valid = 1;
        r->frame_id = h->current_frame_id;
        r->upscaled_width = h->UpscaledWidth;
        r->frame_width = h->FrameWidth;
        r->frame_height = h->FrameHeight;
        r->render_width = h->RenderWidth;
        r->render_height = h->RenderHeight;
        r->mi_cols = h->MiCols;
        r->mi_rows = h->MiRows;
        r->frame_type = h->frame_type;
        r->order_hint = h->order_hint;
        r->showable = h->showable_frame;
        memcpy(r->saved_order_hints, h->OrderHints, sizeof r->saved_order_hints);
        memcpy(r->gm_params, h->gm_params, sizeof r->gm_params);
        memcpy(r->lf_ref_deltas, h->loop_filter_ref_deltas, sizeof r->lf_ref_deltas);
        memcpy(r->lf_mode_deltas, h->loop_filter_mode_deltas, sizeof r->lf_mode_deltas);
        memcpy(r->feature_enabled, h->FeatureEnabled, sizeof r->feature_enabled);
        memcpy(r->feature_data, h->FeatureData, sizeof r->feature_data);
        r->film_grain = h->film_grain;
        r->bit_depth = s->BitDepth;
        r->subsampling_x = s->subsampling_x;
        r->subsampling_y = s->subsampling_y;
        r->slot = slot;
        r->fence = fence;
    }
}

/* ---------------------------------------------------------------- tiles (5.11.1) */
static int append_tile(struct n48_av1 *v, const uint8_t *data, size_t size) {
    if (v->num_tiles >= (int)MAX_TILES) { REFUSE(v, "more than 256 tiles"); return -1; }
    if (size > MAX_TILE_BYTES || v->tile_bytes > MAX_TILE_BYTES - size) { REFUSE(v, "tile data over the service's bitstream"); return -1; }
    const size_t need = v->tile_bytes + size;
    if (need > v->tile_cap) {
        size_t cap = v->tile_cap ? v->tile_cap : 65536;
        while (cap < need) cap *= 2;
        uint8_t *n = realloc(v->tiles, cap);
        if (!n) { v->why = "out of memory"; return -1; }
        v->tiles = n;
        v->tile_cap = cap;
    }
    v->tile_off[v->num_tiles] = (uint32_t)v->tile_bytes;
    v->tile_size[v->num_tiles] = (uint32_t)size;
    v->num_tiles++;
    memcpy(v->tiles + v->tile_bytes, data, size);
    v->tile_bytes += size;
    return 0;
}
static int tile_group(struct n48_av1 *v, const uint8_t *data, size_t sz, bool *last) {
    const struct n48_av1_hdr *h = &v->fh;
    BR b = {data, sz, 0, false};
    const int NumTiles = h->TileCols * h->TileRows;
    if (NumTiles > (int)MAX_TILES) { REFUSE(v, "more than 256 tiles"); return -1; }
    if (h->TileSizeBytes < 1 || h->TileSizeBytes > 4) return -1;
    int tg_start = 0, tg_end = NumTiles - 1;
    if (NumTiles > 1 && f(&b, 1)) { /* tile_start_and_end_present_flag */
        const int tileBits = h->TileColsLog2 + h->TileRowsLog2;
        tg_start = (int)f(&b, tileBits);
        tg_end = (int)f(&b, tileBits);
        if (tg_end < tg_start || tg_end >= NumTiles) return -1;
    }
    if (tg_start != v->next_tile) return -1; /* each tile group starts where the previous one ended */
    byte_alignment(&b);
    size_t pos = b.pos / 8;
    if (b.overrun || pos > sz) return -1;
    for (int t = tg_start; t <= tg_end; t++) {
        size_t tileSize;
        if (t == tg_end) tileSize = sz - pos;
        else {
            if ((size_t)h->TileSizeBytes > sz - pos) return -1;
            uint32_t le = 0;
            for (int i = 0; i < h->TileSizeBytes; i++) le |= (uint32_t)data[pos + i] << (8 * i);
            tileSize = (size_t)le + 1;
            pos += (size_t)h->TileSizeBytes;
        }
        if (!tileSize || tileSize > sz - pos) return -1;
        if (append_tile(v, data + pos, tileSize)) return -1;
        pos += tileSize;
    }
    v->next_tile = tg_end + 1;
    *last = tg_end == NumTiles - 1;
    return 0;
}

/* ---------------------------------------------------------------- what the service decodes */
static const char *seq_unsupported(const Seq *s) {
    if (s->seq_profile != 0) return "profile is not Main";
    if (s->BitDepth != 8 && s->BitDepth != 10) return "12-bit";
    if (s->mono_chrome) return "monochrome";
    if (s->subsampling_x != 1 || s->subsampling_y != 1) return "not 4:2:0";
    return NULL;
}

/* ---------------------------------------------------------------- the message (Mesa build_av1_msg, radeonsi's inputs) */
#define SETF(cond, mask) (msg->frame_header_flags |= (cond) ? (uint32_t)(mask) : 0u)
static void build_message(struct n48_av1 *v, int slot, const int ref_slot[8]) {
    const struct n48_av1_hdr *h = &v->fh;
    const Seq *s = &v->next.seq;
    rvcn_dec_message_av1_t *msg = &v->msg;
    memset(msg, 0, sizeof *msg);
    SETF(h->show_frame, RDECODE_FRAME_HDR_INFO_AV1_SHOW_FRAME_MASK);
    SETF(h->disable_cdf_update, RDECODE_FRAME_HDR_INFO_AV1_DISABLE_CDF_UPDATE_MASK);
    SETF(!h->disable_frame_end_update_cdf, RDECODE_FRAME_HDR_INFO_AV1_REFRESH_FRAME_CONTEXT_MASK);
    SETF(h->frame_type == INTRA_ONLY_FRAME, RDECODE_FRAME_HDR_INFO_AV1_INTRA_ONLY_MASK);
    SETF(h->allow_intrabc, RDECODE_FRAME_HDR_INFO_AV1_ALLOW_INTRABC_MASK);
    SETF(h->allow_high_precision_mv, RDECODE_FRAME_HDR_INFO_AV1_ALLOW_HIGH_PRECISION_MV_MASK);
    SETF(s->mono_chrome, RDECODE_FRAME_HDR_INFO_AV1_MONOCHROME_MASK);
    SETF(h->skip_mode_present, RDECODE_FRAME_HDR_INFO_AV1_SKIP_MODE_FLAG_MASK);
    SETF(h->using_qmatrix, RDECODE_FRAME_HDR_INFO_AV1_USING_QMATRIX_MASK); /* radeonsi: qm_y != 0xff */
    SETF(s->enable_filter_intra, RDECODE_FRAME_HDR_INFO_AV1_ENABLE_FILTER_INTRA_MASK);
    SETF(s->enable_intra_edge_filter, RDECODE_FRAME_HDR_INFO_AV1_ENABLE_INTRA_EDGE_FILTER_MASK);
    SETF(s->enable_interintra_compound, RDECODE_FRAME_HDR_INFO_AV1_ENABLE_INTERINTRA_COMPOUND_MASK);
    SETF(s->enable_masked_compound, RDECODE_FRAME_HDR_INFO_AV1_ENABLE_MASKED_COMPOUND_MASK);
    SETF(h->allow_warped_motion, RDECODE_FRAME_HDR_INFO_AV1_ALLOW_WARPED_MOTION_MASK);
    SETF(s->enable_dual_filter, RDECODE_FRAME_HDR_INFO_AV1_ENABLE_DUAL_FILTER_MASK);
    SETF(s->OrderHintBits != 0, RDECODE_FRAME_HDR_INFO_AV1_ENABLE_ORDER_HINT_MASK);
    SETF(s->enable_jnt_comp, RDECODE_FRAME_HDR_INFO_AV1_ENABLE_JNT_COMP_MASK);
    SETF(h->use_ref_frame_mvs, RDECODE_FRAME_HDR_INFO_AV1_ALLOW_REF_FRAME_MVS_MASK);
    SETF(h->allow_screen_content_tools, RDECODE_FRAME_HDR_INFO_AV1_ALLOW_SCREEN_CONTENT_TOOLS_MASK);
    SETF(h->force_integer_mv, RDECODE_FRAME_HDR_INFO_AV1_CUR_FRAME_FORCE_INTEGER_MV_MASK);
    SETF(h->loop_filter_delta_enabled, RDECODE_FRAME_HDR_INFO_AV1_MODE_REF_DELTA_ENABLED_MASK);
    SETF(h->loop_filter_delta_update, RDECODE_FRAME_HDR_INFO_AV1_MODE_REF_DELTA_UPDATE_MASK);
    SETF(h->delta_q_present, RDECODE_FRAME_HDR_INFO_AV1_DELTA_Q_PRESENT_FLAG_MASK);
    SETF(h->delta_lf_present, RDECODE_FRAME_HDR_INFO_AV1_DELTA_LF_PRESENT_FLAG_MASK);
    SETF(h->reduced_tx_set, RDECODE_FRAME_HDR_INFO_AV1_REDUCED_TX_SET_USED_MASK);
    SETF(h->segmentation_enabled, RDECODE_FRAME_HDR_INFO_AV1_SEGMENTATION_ENABLED_MASK);
    SETF(h->segmentation_update_map, RDECODE_FRAME_HDR_INFO_AV1_SEGMENTATION_UPDATE_MAP_MASK);
    SETF(h->segmentation_temporal_update, RDECODE_FRAME_HDR_INFO_AV1_SEGMENTATION_TEMPORAL_UPDATE_MASK);
    SETF(h->delta_lf_multi, RDECODE_FRAME_HDR_INFO_AV1_DELTA_LF_MULTI_MASK);
    SETF(h->is_motion_mode_switchable, RDECODE_FRAME_HDR_INFO_AV1_SWITCHABLE_SKIP_MODE_MASK);
    SETF(!h->refresh_frame_flags, RDECODE_FRAME_HDR_INFO_AV1_SKIP_REFERENCE_UPDATE_MASK);
    SETF(!s->enable_ref_frame_mvs, RDECODE_FRAME_HDR_INFO_AV1_DISABLE_REF_FRAME_MVS_MASK);

    msg->frame_offset = (unsigned)h->order_hint;
    msg->profile = (unsigned char)s->seq_profile;
    msg->frame_type = (unsigned char)h->frame_type;
    msg->primary_ref_frame = (unsigned char)h->primary_ref_frame;
    msg->curr_pic_idx = (unsigned char)slot;
    msg->sb_size = (unsigned char)s->use_128x128_superblock;
    msg->interp_filter = (unsigned char)h->interpolation_filter;
    msg->filter_level[0] = (unsigned char)h->loop_filter_level[0];
    msg->filter_level[1] = (unsigned char)h->loop_filter_level[1];
    msg->filter_level_u = (unsigned char)h->loop_filter_level[2];
    msg->filter_level_v = (unsigned char)h->loop_filter_level[3];
    msg->sharpness_level = (unsigned char)h->loop_filter_sharpness;
    msg->mode_deltas[0] = (signed char)h->loop_filter_mode_deltas[0];
    msg->mode_deltas[1] = (signed char)h->loop_filter_mode_deltas[1];
    msg->base_qindex = (unsigned char)h->base_q_idx;
    msg->y_dc_delta_q = (signed char)h->DeltaQYDc;
    msg->u_dc_delta_q = (signed char)h->DeltaQUDc;
    msg->v_dc_delta_q = (signed char)h->DeltaQVDc;
    msg->u_ac_delta_q = (signed char)h->DeltaQUAc;
    msg->v_ac_delta_q = (signed char)h->DeltaQVAc;
    /* radeonsi: qm_* = 0xff when the frame has no quantizer matrix */
    msg->qm_y = (signed char)(h->using_qmatrix ? h->qm_y : 0xff);
    msg->qm_u = (signed char)(h->using_qmatrix ? h->qm_u : 0xff);
    msg->qm_v = (signed char)(h->using_qmatrix ? h->qm_v : 0xff);
    msg->delta_q_res = (signed char)(1 << h->delta_q_res);
    msg->delta_lf_res = (signed char)(1 << h->delta_lf_res);
    msg->tile_cols = (unsigned char)h->TileCols;
    msg->tile_rows = (unsigned char)h->TileRows;
    msg->tx_mode = (unsigned char)h->TxMode;
    msg->reference_mode = h->reference_select ? 2 : 0;
    msg->chroma_format = s->mono_chrome ? 0 : 1;
    msg->tile_size_bytes = 0xff;
    msg->context_update_tile_id = (unsigned)h->context_update_tile_id;
    /* the session size (the kernel writes its own over these four) */
    msg->max_width = (unsigned)h->UpscaledWidth;
    msg->max_height = (unsigned)h->FrameHeight;
    msg->width = (unsigned)h->UpscaledWidth; /* no superres in this service: width = upscaled width */
    msg->height = (unsigned)h->FrameHeight;
    msg->superres_upscaled_width = (unsigned)h->UpscaledWidth;
    msg->superres_scale_denominator = (unsigned char)h->SuperresDenom;
    msg->order_hint_bits = (unsigned char)s->OrderHintBits;
    msg->bit_depth_luma_minus8 = msg->bit_depth_chroma_minus8 = (unsigned char)(s->BitDepth - 8);
    if (s->BitDepth > 8) msg->p010_mode = msg->msb_mode = 1; /* the target is always P010 for 10-bit */
    /* tile starts in superblocks (VA picture_av1.c: tile_col_start_sb[TileCols] = sbCols) */
    const int sbShift = s->use_128x128_superblock ? 5 : 4;
    for (int i = 0; i <= h->TileCols; i++)
        msg->tile_col_start_sb[i] = (unsigned)((h->MiColStarts[i] + (1 << sbShift) - 1) >> sbShift);
    for (int i = 0; i <= h->TileRows; i++)
        msg->tile_row_start_sb[i] = (unsigned)((h->MiRowStarts[i] + (1 << sbShift) - 1) >> sbShift);
    for (int i = 0; i < NUM_REF; i++) {
        msg->ref_frame_map[i] = (unsigned char)(ref_slot[i] >= 0 ? ref_slot[i] : N48V_AV1_NONE);
        msg->ref_deltas[i] = (signed char)h->loop_filter_ref_deltas[i];
        /* VA wm[i - 1] -> message global_motion[i] (radeonsi si_dec_av1); [0] stays identity with zero parameters */
        if (i) {
            msg->global_motion[i].wmtype = (rvcn_dec_transformation_type_e)h->gm_type[i];
            for (int j = 0; j < 6; j++) msg->global_motion[i].wmmat[j] = h->gm_params[i][j];
        }
    }
    for (int i = 0; i < 7; i++) {
        msg->frame_refs[i] = (unsigned char)(h->FrameIsIntra ? N48V_AV1_NONE : ref_slot[h->ref_frame_idx[i]]);
        msg->ref_frame_sign_bias[i] = (unsigned char)(v->sign_bias_spec ? h->RefFrameSignBias[1 + i] : 0);
    }
    for (int i = 0; i < 8; i++) {
        unsigned mask = 0;
        for (int j = 0; j < 8; j++) mask |= (unsigned)(h->FeatureEnabled[i][j] != 0) << j;
        int qindex = h->base_q_idx;
        if (h->segmentation_enabled && (mask & 1u)) qindex = clip3(0, 255, h->base_q_idx + h->FeatureData[i][0]);
        msg->seg_lossless_flag |= (unsigned char)((qindex == 0 && !h->DeltaQYDc && !h->DeltaQUDc && !h->DeltaQVDc &&
                                                   !h->DeltaQUAc && !h->DeltaQVAc) << i);
        msg->feature_mask[i] = (unsigned char)mask;
        for (int j = 0; j < 8; j++) {
            msg->feature_data[i][j] = h->FeatureData[i][j];
            if (mask & (1u << j)) {
                msg->last_active_segid = (unsigned char)i;
                if (j >= 5) msg->preskip_segid = 1;
            }
        }
    }
    msg->cdef_damping = (unsigned char)h->CdefDamping;
    msg->cdef_bits = (unsigned char)h->cdef_bits;
    for (int i = 0; i < 8; i++) {
        msg->cdef_strengths[i] = (unsigned short)((h->cdef_y_pri[i] << 2) | (h->cdef_y_sec[i] & 3));
        msg->cdef_uv_strengths[i] = (unsigned short)((h->cdef_uv_pri[i] << 2) | (h->cdef_uv_sec[i] & 3));
    }
    /* VA picture_av1.c: lr_unit_size = 1 << (6 + shift) (chroma: - uv shift) when any plane restores, else 256 */
    const int uses_lr = h->FrameRestorationType[0] || h->FrameRestorationType[1] || h->FrameRestorationType[2];
    for (int i = 0; i < 3; i++) {
        msg->frame_restoration_type[i] = (unsigned char)h->FrameRestorationType[i];
        msg->log2_restoration_unit_size_minus5[i] = (unsigned char)(uses_lr ? 1 + h->lr_unit_shift - (i ? h->lr_uv_shift : 0) : 3);
    }
    for (int i = 0; i < v->num_tiles; i++) {
        msg->tile_info[i].offset = v->tile_off[i];
        msg->tile_info[i].size = v->tile_size[i];
    }
    rvcn_dec_av1_segment_fg_t *sf = &v->segfg;
    memset(sf, 0, sizeof *sf);
    const struct n48_av1_grain *g = &h->film_grain;
    rvcn_dec_film_grain_params_t *fg = &msg->film_grain;
    fg->apply_grain = (unsigned char)(g->apply_grain != 0);
    if (fg->apply_grain) {
        fg->random_seed = (unsigned short)g->grain_seed;
        fg->grain_scale_shift = (unsigned char)g->grain_scale_shift;
        fg->scaling_shift = (unsigned char)(g->grain_scaling_minus_8 + 8);
        fg->chroma_scaling_from_luma = (unsigned char)g->chroma_scaling_from_luma;
        fg->num_y_points = (unsigned char)g->num_y_points;
        fg->num_cb_points = (unsigned char)g->num_cb_points;
        fg->num_cr_points = (unsigned char)g->num_cr_points;
        fg->cb_mult = (unsigned char)g->cb_mult;
        fg->cb_luma_mult = (unsigned char)g->cb_luma_mult;
        fg->cb_offset = (unsigned short)g->cb_offset;
        fg->cr_mult = (unsigned char)g->cr_mult;
        fg->cr_luma_mult = (unsigned char)g->cr_luma_mult;
        fg->cr_offset = (unsigned short)g->cr_offset;
        fg->bit_depth_minus_8 = (unsigned char)(s->BitDepth - 8);
        for (int i = 0; i < g->num_y_points; i++) {
            fg->scaling_points_y[i][0] = (unsigned char)g->point_y_value[i];
            fg->scaling_points_y[i][1] = (unsigned char)g->point_y_scaling[i];
        }
        for (int i = 0; i < g->num_cb_points; i++) {
            fg->scaling_points_cb[i][0] = (unsigned char)g->point_cb_value[i];
            fg->scaling_points_cb[i][1] = (unsigned char)g->point_cb_scaling[i];
        }
        for (int i = 0; i < g->num_cr_points; i++) {
            fg->scaling_points_cr[i][0] = (unsigned char)g->point_cr_value[i];
            fg->scaling_points_cr[i][1] = (unsigned char)g->point_cr_scaling[i];
        }
        fg->ar_coeff_lag = (unsigned char)g->ar_coeff_lag;
        fg->ar_coeff_shift = (unsigned char)(g->ar_coeff_shift_minus_6 + 6);
        for (int i = 0; i < 24; i++) fg->ar_coeffs_y[i] = (signed char)(g->ar_coeffs_y_plus_128[i] - 128);
        for (int i = 0; i < 25; i++) {
            fg->ar_coeffs_cb[i] = (signed char)(g->ar_coeffs_cb_plus_128[i] - 128);
            fg->ar_coeffs_cr[i] = (signed char)(g->ar_coeffs_cr_plus_128[i] - 128);
        }
        fg->clip_to_restricted_range = (unsigned char)g->clip_to_restricted_range;
        fg->overlap_flag = (unsigned char)g->overlap_flag;
        n48_av1_film_grain_buffer(RDECODE_AV1_VER_2, fg, &sf->fg_buf);
    }
    /* seg.feature_data = Mesa's int16_t feature_data[8][8] (little endian), seg.feature_mask = the masks */
    for (int i = 0; i < 8; i++)
        for (int j = 0; j < 8; j++) {
            const uint16_t d = (uint16_t)(int16_t)h->FeatureData[i][j];
            sf->seg.feature_data[2 * (8 * i + j)] = (unsigned char)(d & 0xffu);
            sf->seg.feature_data[2 * (8 * i + j) + 1] = (unsigned char)(d >> 8);
        }
    memcpy(sf->seg.feature_mask, msg->feature_mask, sizeof sf->seg.feature_mask);
}
#undef SETF

/* ---------------------------------------------------------------- frame ready */
static int frame_ready(struct n48_av1 *v, struct n48_av1_info *info) {
    const struct n48_av1_hdr *h = &v->fh;
    const Seq *s = &v->next.seq;
    if (v->num_tiles != h->TileCols * h->TileRows) { v->why = "tiles missing"; return N48_AV1_BAD; }
    /* The slot of this picture: any of the 9 slots no reference name holds. */
    int ref_slot[8];
    unsigned used = 0;
    for (int i = 0; i < NUM_REF; i++) {
        const Ref *r = &v->next.ref[i];
        ref_slot[i] = r->valid && r->slot >= 0 ? r->slot : -1;
        if (ref_slot[i] >= 0) used |= 1u << ref_slot[i];
    }
    int slot = 0;
    while (slot < (int)N48V_AV1_SLOTS && (used & (1u << slot))) slot++;
    if (slot >= (int)N48V_AV1_SLOTS) { v->why = "no free slot"; return N48_AV1_BAD; }
    const uint64_t fence = v->next.fence + 1;
    memset(&v->req, 0, sizeof v->req);
    struct n48v_av1 *p = (struct n48v_av1 *)(void *)&v->req.pic;
    _Static_assert(sizeof(struct n48v_av1) <= sizeof v->req.pic, "AV1 picture fits the request");
    p->slot = (uint32_t)slot;
    for (int i = 0; i < NUM_REF; i++) {
        p->ref_slot[i] = ref_slot[i] >= 0 ? (uint32_t)ref_slot[i] : N48V_AV1_NONE;
        p->ref_fence[i] = ref_slot[i] >= 0 ? v->next.ref[i].fence : 0;
    }
    for (int i = 0; i < 7; i++) p->frame_refs[i] = (uint8_t)(h->FrameIsIntra ? N48V_AV1_NONE : (unsigned)h->ref_frame_idx[i]);
    v->req.version = N48V_VERSION;
    v->req.fence = fence;
    v->req.bitstream_bytes = (uint32_t)v->tile_bytes;
    build_message(v, slot, ref_slot);
    info->width = (uint32_t)h->UpscaledWidth;
    info->height = (uint32_t)h->FrameHeight;
    info->render_width = (uint32_t)h->RenderWidth;
    info->render_height = (uint32_t)h->RenderHeight;
    info->slot = (uint32_t)slot;
    info->fence = fence;
    info->bit_depth = (uint32_t)s->BitDepth;
    info->order_hint = (uint32_t)h->order_hint;
    info->tiles = (uint32_t)v->num_tiles;
    info->tile_bytes = (uint32_t)v->tile_bytes;
    info->frame_type = (uint8_t)h->frame_type;
    info->show_frame = (uint8_t)h->show_frame;
    info->showable_frame = (uint8_t)h->showable_frame;
    info->key = h->frame_type == KEY_FRAME;
    info->apply_grain = (uint8_t)(h->film_grain.apply_grain != 0);
    info->refresh = (uint8_t)h->refresh_frame_flags;
    info->error_resilient = (uint8_t)h->error_resilient_mode;
    /* state after a successful decode */
    v->next.fence = fence;
    reference_update(v, slot, fence);
    v->pending = 1;
    return N48_AV1_DECODE;
}

/* checks of a parsed (not show-existing) frame header against what the service decodes */
static int frame_supported(struct n48_av1 *v) {
    const struct n48_av1_hdr *h = &v->fh;
    const char *why = seq_unsupported(&v->next.seq);
    if (why) { REFUSE(v, why); return 0; }
    if (h->use_superres || h->UpscaledWidth != h->FrameWidth) { REFUSE(v, "superres"); return 0; }
    /* 0.2.2: intra block copy is decoded. The frame header flag (RDECODE_FRAME_HDR_INFO_AV1_ALLOW_INTRABC) was always sent, the
     * loop filter / CDEF / restoration parameters of such a frame are already forced off above (as the syntax says), and Mesa
     * sends nothing else for it. Until 0.2.1 the frame was refused: a browser then reopened the decoder on every such frame. */
    if (h->TileCols * h->TileRows > (int)MAX_TILES) { REFUSE(v, "more than 256 tiles"); return 0; }
    if (!h->FrameIsIntra)
        for (int i = 0; i < 7; i++) {
            const Ref *r = &v->next.ref[h->ref_frame_idx[i]];
            if (r->upscaled_width != h->UpscaledWidth || r->frame_height != h->FrameHeight) { REFUSE(v, "reference scaling"); return 0; }
            if (r->bit_depth != v->next.seq.BitDepth) { REFUSE(v, "reference of another bit depth"); return 0; }
        }
    return 1;
}

static int show_existing(struct n48_av1 *v, struct n48_av1_info *info) {
    const struct n48_av1_hdr *h = &v->fh;
    Ref *ref = v->next.ref;
    const Ref *r = &ref[h->frame_to_show_map_idx];
    if (!r->valid || r->slot < 0) { v->why = "show_existing of a frame never decoded"; return N48_AV1_MISSING; }
    info->show_existing = info->show_frame = 1;
    info->width = (uint32_t)r->upscaled_width;
    info->height = (uint32_t)r->frame_height;
    info->render_width = (uint32_t)r->render_width;
    info->render_height = (uint32_t)r->render_height;
    info->slot = (uint32_t)r->slot;
    info->fence = r->fence;
    info->bit_depth = (uint32_t)r->bit_depth;
    info->order_hint = (uint32_t)r->order_hint;
    info->frame_type = (uint8_t)r->frame_type;
    info->key = r->frame_type == KEY_FRAME;
    info->apply_grain = (uint8_t)(r->film_grain.apply_grain != 0);
    info->refresh = (uint8_t)h->refresh_frame_flags;
    if (r->frame_type == KEY_FRAME) {
        /* 7.21 frame loading + 7.20 update with refresh_frame_flags = allFrames: every name now holds this frame */
        const Ref shown = *r;
        for (int i = 0; i < NUM_REF; i++) ref[i] = shown;
        for (int i = 0; i < NUM_REF; i++) ref[i].showable = 0;
    }
    v->pending = 1;
    return N48_AV1_SHOW;
}

/* ---------------------------------------------------------------- API */
struct n48_av1 *n48_av1_new(void) {
    struct n48_av1 *v = calloc(1, sizeof *v);
    if (!v) return NULL;
    for (int i = 0; i < NUM_REF; i++) v->cur.ref[i].slot = -1;
    v->next = v->cur;
    return v;
}
void n48_av1_free(struct n48_av1 *v) {
    if (!v) return;
    free(v->tiles);
    free(v);
}
void n48_av1_commit(struct n48_av1 *v) { if (v && v->pending) { v->cur = v->next; v->pending = 0; } }
void n48_av1_cancel(struct n48_av1 *v) { if (v) { v->pending = 0; v->next = v->cur; } }
void n48_av1_set_sign_bias(struct n48_av1 *v, int spec_values) { if (v) v->sign_bias_spec = spec_values != 0; }
uint32_t n48_av1_named_slots(const struct n48_av1 *v) {
    uint32_t m = 0;
    for (int i = 0; v && i < NUM_REF; i++) if (v->cur.ref[i].valid && v->cur.ref[i].slot >= 0) m |= 1u << v->cur.ref[i].slot;
    return m;
}
const struct n48v_decode *n48_av1_request(const struct n48_av1 *v) { return &v->req; }
const rvcn_dec_message_av1_t *n48_av1_message(const struct n48_av1 *v) { return &v->msg; }
const rvcn_dec_av1_segment_fg_t *n48_av1_segfg(const struct n48_av1 *v) { return &v->segfg; }
const uint8_t *n48_av1_tiles(const struct n48_av1 *v, size_t *bytes) { if (bytes) *bytes = v->tile_bytes; return v->tiles; }
const struct n48_av1_hdr *n48_av1_header(const struct n48_av1 *v) { return &v->fh; }
void n48_av1_sequence(const struct n48_av1 *v, struct n48_av1_seq_info *o) {
    memset(o, 0, sizeof *o);
    const Seq *s = &v->cur.seq;
    if (!s->valid) return;
    o->valid = 1;
    o->profile = (uint32_t)s->seq_profile;
    o->bit_depth = (uint32_t)s->BitDepth;
    o->mono = (uint32_t)s->mono_chrome;
    o->subsampling_x = (uint32_t)s->subsampling_x;
    o->subsampling_y = (uint32_t)s->subsampling_y;
    o->max_width = (uint32_t)s->max_frame_width_minus_1 + 1;
    o->max_height = (uint32_t)s->max_frame_height_minus_1 + 1;
    o->film_grain = (uint32_t)s->film_grain_params_present;
    o->still = (uint32_t)s->still_picture;
    o->reduced_still = (uint32_t)s->reduced_still_picture_header;
    o->use_128 = (uint32_t)s->use_128x128_superblock;
    o->enable_superres = (uint32_t)s->enable_superres;
    o->order_hint_bits = (uint32_t)s->OrderHintBits;
    o->enable_filter_intra = (uint32_t)s->enable_filter_intra;
    o->enable_intra_edge_filter = (uint32_t)s->enable_intra_edge_filter;
    o->enable_interintra_compound = (uint32_t)s->enable_interintra_compound;
    o->enable_masked_compound = (uint32_t)s->enable_masked_compound;
    o->enable_dual_filter = (uint32_t)s->enable_dual_filter;
    o->enable_jnt_comp = (uint32_t)s->enable_jnt_comp;
    o->enable_ref_frame_mvs = (uint32_t)s->enable_ref_frame_mvs;
    o->enable_cdef = (uint32_t)s->enable_cdef;
    o->enable_restoration = (uint32_t)s->enable_restoration;
    o->enable_warped_motion = (uint32_t)s->enable_warped_motion;
}

static int fail(struct n48_av1 *v, struct n48_av1_info *info, int kind, const char *why) {
    if (why && !v->why) v->why = why;
    info->why = v->why ? v->why : "corrupt";
    v->pending = 0;
    v->next = v->cur;
    return kind;
}

int n48_av1_next(struct n48_av1 *v, const uint8_t *data, size_t size, size_t *pos, struct n48_av1_info *info) {
    if (!info) return N48_AV1_BAD;
    memset(info, 0, sizeof *info);
    if (!v || !pos || (!data && size) || *pos > size) { info->why = "argument"; return N48_AV1_BAD; }
    v->pending = 0;
    v->next = v->cur;
    v->why = NULL;
    v->unsupported = v->missing = 0;
    int in_frame = 0;
    while (*pos < size) {
        const size_t off = *pos;
        const uint8_t hdr = data[off];
        if (hdr & 0x80) return fail(v, info, N48_AV1_BAD, "obu_forbidden_bit");
        const int type = (hdr >> 3) & 15, ext = (hdr >> 2) & 1, has_size = (hdr >> 1) & 1;
        size_t hlen = 1;
        v->temporal_id = v->spatial_id = 0;
        if (ext) {
            if (off + 1 >= size) return fail(v, info, N48_AV1_BAD, "OBU header");
            v->temporal_id = (data[off + 1] >> 5) & 7;
            v->spatial_id = (data[off + 1] >> 3) & 3;
            hlen = 2;
        }
        uint64_t obu_size;
        if (off + hlen > size) return fail(v, info, N48_AV1_BAD, "OBU header");
        if (has_size) {
            const int n = leb128(data + off + hlen, size - off - hlen, &obu_size);
            if (n < 0) return fail(v, info, N48_AV1_BAD, "OBU size");
            hlen += (size_t)n;
        } else obu_size = size - off - hlen;
        if (hlen > size - off || obu_size > size - off - hlen) return fail(v, info, N48_AV1_BAD, "OBU size");
        const uint8_t *payload = data + off + hlen;
        const size_t end = off + hlen + (size_t)obu_size;
        *pos = end;
        if (type != OBU_SEQUENCE_HEADER && type != OBU_TEMPORAL_DELIMITER && ext && v->next.seq.OperatingPointIdc) {
            const int idc = v->next.seq.OperatingPointIdc;
            if (!((idc >> v->temporal_id) & 1) || !((idc >> (v->spatial_id + 8)) & 1)) continue; /* not in operating point 0 */
        }
        switch (type) {
        case OBU_SEQUENCE_HEADER: {
            BR b = {payload, (size_t)obu_size, 0, false};
            Seq s;
            if (parse_sequence_header(&b, &s)) return fail(v, info, N48_AV1_BAD, "sequence header");
            /* a sequence header is in force from here whatever happens to the frames: not part of commit / cancel */
            v->cur.seq = v->next.seq = s;
            break;
        }
        case OBU_TEMPORAL_DELIMITER:
            if (in_frame) return fail(v, info, N48_AV1_BAD, "temporal delimiter inside a frame");
            break;
        case OBU_FRAME_HEADER:
        case OBU_REDUNDANT_FRAME_HEADER:
        case OBU_FRAME: {
            if (!v->next.seq.valid) return fail(v, info, N48_AV1_BAD, "frame before a sequence header");
            if (in_frame) {
                if (type == OBU_FRAME) return fail(v, info, N48_AV1_BAD, "frame inside a frame");
                break; /* a redundant copy of the header */
            }
            if (type == OBU_REDUNDANT_FRAME_HEADER) break; /* its frame header was lost: nothing to repeat */
            BR b = {payload, (size_t)obu_size, 0, false};
            if (uncompressed_header(&b, v)) return fail(v, info, N48_AV1_BAD, "frame header");
            if (v->missing) return fail(v, info, N48_AV1_MISSING, NULL);
            if (v->fh.show_existing_frame) {
                if (type == OBU_FRAME) return fail(v, info, N48_AV1_BAD, "show_existing_frame in a frame OBU");
                const int kind = show_existing(v, info);
                if (kind != N48_AV1_SHOW) return fail(v, info, kind, NULL);
                return kind;
            }
            if (!frame_supported(v)) return fail(v, info, N48_AV1_UNSUPPORTED, NULL);
            in_frame = 1;
            v->num_tiles = 0;
            v->next_tile = 0;
            v->tile_bytes = 0;
            if (type == OBU_FRAME) {
                byte_alignment(&b);
                const size_t hb = b.pos / 8;
                if (b.overrun || hb > obu_size) return fail(v, info, N48_AV1_BAD, "frame header");
                bool last = false;
                if (tile_group(v, payload + hb, (size_t)obu_size - hb, &last))
                    return fail(v, info, v->unsupported ? N48_AV1_UNSUPPORTED : N48_AV1_BAD, "tile group");
                if (last) {
                    const int kind = frame_ready(v, info);
                    return kind == N48_AV1_DECODE ? kind : fail(v, info, kind, NULL);
                }
            }
            break;
        }
        case OBU_TILE_GROUP: {
            if (!in_frame) return fail(v, info, N48_AV1_BAD, "tile group without a frame header");
            bool last = false;
            if (tile_group(v, payload, (size_t)obu_size, &last))
                return fail(v, info, v->unsupported ? N48_AV1_UNSUPPORTED : N48_AV1_BAD, "tile group");
            if (last) {
                const int kind = frame_ready(v, info);
                return kind == N48_AV1_DECODE ? kind : fail(v, info, kind, NULL);
            }
            break;
        }
        case OBU_TILE_LIST:
            return fail(v, info, N48_AV1_UNSUPPORTED, "large scale tile");
        default:
            break; /* metadata, padding, reserved */
        }
    }
    if (in_frame) return fail(v, info, N48_AV1_BAD, "temporal unit ends inside a frame");
    return N48_AV1_END;
}

int n48_av1_config(struct n48_av1 *v, const uint8_t *av1c, size_t bytes) {
    if (!v || !av1c || bytes < 4) return N48_AV1_BAD;
    if (av1c[0] != 0x81) return N48_AV1_BAD; /* marker 1, version 1 */
    /* the record's own fields: seq_profile, high_bitdepth, twelve_bit, monochrome, chroma_subsampling */
    const unsigned profile = av1c[1] >> 5, high = (av1c[2] >> 6) & 1, twelve = (av1c[2] >> 5) & 1, mono = (av1c[2] >> 4) & 1;
    const unsigned ssx = (av1c[2] >> 3) & 1, ssy = (av1c[2] >> 2) & 1;
    (void)high;
    if (profile != 0 || twelve || mono || !ssx || !ssy) return N48_AV1_UNSUPPORTED;
    size_t pos = 4;
    struct n48_av1_info info;
    while (pos < bytes) {
        const int kind = n48_av1_next(v, av1c, bytes, &pos, &info);
        if (kind == N48_AV1_END) break;
        n48_av1_cancel(v);
        return kind == N48_AV1_UNSUPPORTED ? kind : N48_AV1_BAD; /* configOBUs hold no frame */
    }
    if (v->cur.seq.valid && seq_unsupported(&v->cur.seq)) return N48_AV1_UNSUPPORTED;
    return N48_AV1_END;
}
