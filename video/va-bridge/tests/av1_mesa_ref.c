/* Mesa's own AV1 message and film grain code (extracted unchanged from ac_vcn_dec.c by extract_mesa.sh), fed the way
 * radeonsi si_dec_av1 + the VA frontend (picture_av1.c) feed it, from the parser's header record. An independent second
 * mapping: tests/av1_stream_test.c compares its 3584 + 20736 bytes with ours for every decoded frame. */
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include "util/macros.h"
#include "util/u_math.h"
#include "ac_vcn_dec.h"
#include "ac_vcn_av1_default.h"
#include "av1_header.h"
struct ac_vcn_decoder { uint32_t av1_version; };
struct cmd_buffer { struct ac_vcn_decoder *dec; void *it_probs_ptr; };
#include "mesa_av1_extract.inc"

void mesa_av1_grain(unsigned version, const void *params, void *buf) {
    rvcn_dec_film_grain_params_t p;
    memcpy(&p, params, sizeof p);
    ac_vcn_av1_init_film_grain_buffer(version, &p, (rvcn_dec_av1_fg_init_buf_t *)buf);
}

static unsigned logbase2(unsigned v) { unsigned r = 0; while (v >>= 1) r++; return r; }

int mesa_av1_build(const struct n48_av1_hdr *h, const struct n48_av1_seq_info *s, int slot, const int ref_slot[8],
                   const uint32_t *toff, const uint32_t *tsize, int ntiles, void *msg_out, void *segfg_out) {
    static struct ac_video_dec_decode_cmd cmd;
    memset(&cmd, 0, sizeof cmd);
    struct ac_vcn_decoder dec = {RDECODE_AV1_VER_2};
    struct cmd_buffer cb = {&dec, segfg_out};
    cmd.decode_surface.format = s->bit_depth > 8 ? PIPE_FORMAT_P010 : PIPE_FORMAT_NV12;
    struct ac_video_dec_av1 *av1 = &cmd.codec_param.av1;
    av1->width = (uint32_t)h->UpscaledWidth;
    av1->height = (uint32_t)h->FrameHeight;
    av1->max_width = (uint32_t)h->UpscaledWidth;
    av1->max_height = (uint32_t)h->FrameHeight;
    av1->superres_denom = (uint8_t)h->SuperresDenom;
    av1->bit_depth = (uint8_t)s->bit_depth;
    av1->seq_profile = (uint8_t)s->profile;
    av1->tx_mode = (uint8_t)h->TxMode;
    av1->frame_type = (uint8_t)h->frame_type;
    av1->primary_ref_frame = (uint8_t)h->primary_ref_frame;
    av1->order_hints = (uint8_t)h->order_hint;
    av1->order_hint_bits = (uint8_t)s->order_hint_bits; /* VA: minus_1 + 1 (1 even without order hints); ours: the spec value */
    av1->interp_filter = (uint8_t)h->interpolation_filter;
    av1->loop_filter.loop_filter_flags.mode_ref_delta_enabled = h->loop_filter_delta_enabled;
    av1->loop_filter.loop_filter_flags.mode_ref_delta_update = h->loop_filter_delta_update;
    av1->loop_filter.loop_filter_flags.delta_lf_multi = h->delta_lf_multi;
    av1->loop_filter.loop_filter_flags.delta_lf_present = h->delta_lf_present;
    for (int i = 0; i < 4; i++) av1->loop_filter.loop_filter_level[i] = (uint8_t)h->loop_filter_level[i];
    av1->loop_filter.loop_filter_sharpness = (uint8_t)h->loop_filter_sharpness;
    for (int i = 0; i < 8; i++) av1->loop_filter.loop_filter_ref_deltas[i] = (int8_t)h->loop_filter_ref_deltas[i];
    for (int i = 0; i < 2; i++) av1->loop_filter.loop_filter_mode_deltas[i] = (int8_t)h->loop_filter_mode_deltas[i];
    av1->loop_filter.delta_lf_res = (uint8_t)h->delta_lf_res;
    /* VA picture_av1.c lr_unit_size, radeonsi util_logbase2(size) - 5 */
    const int use_lr = h->FrameRestorationType[0] || h->FrameRestorationType[1] || h->FrameRestorationType[2];
    unsigned lr_size[3];
    lr_size[0] = use_lr ? 1u << (6 + h->lr_unit_shift) : 256u;
    lr_size[1] = lr_size[2] = use_lr ? 1u << (6 + h->lr_unit_shift - h->lr_uv_shift) : 256u;
    for (int i = 0; i < 3; i++) {
        av1->loop_restoration.frame_restoration_type[i] = (uint8_t)h->FrameRestorationType[i];
        av1->loop_restoration.log2_restoration_size_minus5[i] = (uint16_t)(logbase2(lr_size[i]) - 5);
    }
    av1->quantization.flags.delta_q_present = h->delta_q_present;
    av1->quantization.delta_q_res = (uint8_t)h->delta_q_res;
    av1->quantization.base_q_idx = (uint8_t)h->base_q_idx;
    av1->quantization.delta_q_y_dc = (int8_t)h->DeltaQYDc;
    av1->quantization.delta_q_u_dc = (int8_t)h->DeltaQUDc;
    av1->quantization.delta_q_u_ac = (int8_t)h->DeltaQUAc;
    av1->quantization.delta_q_v_dc = (int8_t)h->DeltaQVDc;
    av1->quantization.delta_q_v_ac = (int8_t)h->DeltaQVAc;
    if (h->using_qmatrix) {
        av1->quantization.qm_y = (uint8_t)h->qm_y; av1->quantization.qm_u = (uint8_t)h->qm_u; av1->quantization.qm_v = (uint8_t)h->qm_v;
    } else av1->quantization.qm_y = av1->quantization.qm_u = av1->quantization.qm_v = 0xff;
    av1->segmentation.flags.segmentation_enabled = h->segmentation_enabled;
    av1->segmentation.flags.segmentation_update_map = h->segmentation_update_map;
    av1->segmentation.flags.segmentation_temporal_update = h->segmentation_temporal_update;
    av1->segmentation.flags.segmentation_update_data = h->segmentation_update_data;
    for (int i = 0; i < 8; i++) {
        uint8_t m = 0;
        for (int j = 0; j < 8; j++) { m |= (uint8_t)((h->FeatureEnabled[i][j] != 0) << j); av1->segmentation.feature_data[i][j] = (int16_t)h->FeatureData[i][j]; }
        av1->segmentation.feature_mask[i] = m;
    }
    av1->cdef.cdef_damping_minus3 = (uint8_t)(h->CdefDamping - 3);
    av1->cdef.cdef_bits = (uint8_t)h->cdef_bits;
    for (int i = 0; i < 8; i++) {
        /* VA cdef_y_strengths = pri << 2 | sec, split again by radeonsi */
        const unsigned y = (unsigned)(h->cdef_y_pri[i] << 2 | h->cdef_y_sec[i]), uv = (unsigned)(h->cdef_uv_pri[i] << 2 | h->cdef_uv_sec[i]);
        av1->cdef.cdef_y_pri_strength[i] = (uint8_t)(y >> 2); av1->cdef.cdef_y_sec_strength[i] = (uint8_t)(y & 3);
        av1->cdef.cdef_uv_pri_strength[i] = (uint8_t)(uv >> 2); av1->cdef.cdef_uv_sec_strength[i] = (uint8_t)(uv & 3);
    }
    const struct n48_av1_grain *g = &h->film_grain;
    av1->film_grain.flags.apply_grain = g->apply_grain;
    if (g->apply_grain) {
        av1->film_grain.flags.chroma_scaling_from_luma = g->chroma_scaling_from_luma;
        av1->film_grain.flags.overlap_flag = g->overlap_flag;
        av1->film_grain.flags.clip_to_restricted_range = g->clip_to_restricted_range;
        av1->film_grain.grain_scaling_minus8 = (uint8_t)g->grain_scaling_minus_8;
        av1->film_grain.ar_coeff_lag = (uint8_t)g->ar_coeff_lag;
        av1->film_grain.ar_coeff_shift_minus6 = (uint8_t)g->ar_coeff_shift_minus_6;
        av1->film_grain.grain_scale_shift = (uint8_t)g->grain_scale_shift;
        av1->film_grain.grain_seed = (uint16_t)g->grain_seed;
        av1->film_grain.num_y_points = (uint8_t)g->num_y_points;
        for (int i = 0; i < 14; i++) { av1->film_grain.point_y_value[i] = (uint8_t)g->point_y_value[i]; av1->film_grain.point_y_scaling[i] = (uint8_t)g->point_y_scaling[i]; }
        av1->film_grain.num_cb_points = (uint8_t)g->num_cb_points;
        av1->film_grain.num_cr_points = (uint8_t)g->num_cr_points;
        for (int i = 0; i < 10; i++) {
            av1->film_grain.point_cb_value[i] = (uint8_t)g->point_cb_value[i]; av1->film_grain.point_cb_scaling[i] = (uint8_t)g->point_cb_scaling[i];
            av1->film_grain.point_cr_value[i] = (uint8_t)g->point_cr_value[i]; av1->film_grain.point_cr_scaling[i] = (uint8_t)g->point_cr_scaling[i];
        }
        /* VA ar_coeffs (signed) + 128 into radeonsi's int8_t plus128 fields */
        for (int i = 0; i < 24; i++) av1->film_grain.ar_coeffs_y_plus128[i] = (int8_t)((g->ar_coeffs_y_plus_128[i] - 128) + 128);
        for (int i = 0; i < 25; i++) {
            av1->film_grain.ar_coeffs_cb_plus128[i] = (int8_t)((g->ar_coeffs_cb_plus_128[i] - 128) + 128);
            av1->film_grain.ar_coeffs_cr_plus128[i] = (int8_t)((g->ar_coeffs_cr_plus_128[i] - 128) + 128);
        }
        av1->film_grain.cb_mult = (uint8_t)g->cb_mult; av1->film_grain.cb_luma_mult = (uint8_t)g->cb_luma_mult; av1->film_grain.cb_offset = (uint16_t)g->cb_offset;
        av1->film_grain.cr_mult = (uint8_t)g->cr_mult; av1->film_grain.cr_luma_mult = (uint8_t)g->cr_luma_mult; av1->film_grain.cr_offset = (uint16_t)g->cr_offset;
    }
    /* VA picture_av1.c tile starts in superblocks, from the tile sizes */
    const int sb128 = s->use_128, shift = sb128 ? 5 : 4;
    const unsigned sbCols = (unsigned)(sb128 ? (h->MiCols + 31) >> 5 : (h->MiCols + 15) >> 4);
    const unsigned sbRows = (unsigned)(sb128 ? (h->MiRows + 31) >> 5 : (h->MiRows + 15) >> 4);
    av1->tile_info.tile_cols = (uint8_t)h->TileCols;
    av1->tile_info.tile_rows = (uint8_t)h->TileRows;
    av1->tile_info.context_update_tile_id = (uint16_t)h->context_update_tile_id;
    if (h->uniform_tile_spacing_flag) {
        const unsigned w = (sbCols + (1u << h->TileColsLog2) - 1) >> h->TileColsLog2, hh = (sbRows + (1u << h->TileRowsLog2) - 1) >> h->TileRowsLog2;
        unsigned i = 0;
        for (unsigned st = 0; st < sbCols; st += w) av1->tile_info.tile_col_start_sb[i++] = (uint16_t)st;
        av1->tile_info.tile_col_start_sb[i] = (uint16_t)sbCols;
        i = 0;
        for (unsigned st = 0; st < sbRows; st += hh) av1->tile_info.tile_row_start_sb[i++] = (uint16_t)st;
        av1->tile_info.tile_row_start_sb[i] = (uint16_t)sbRows;
    } else {
        unsigned st = 0;
        for (int i = 0; i < h->TileCols; i++) { av1->tile_info.tile_col_start_sb[i] = (uint16_t)st; st += (unsigned)((h->MiColStarts[i + 1] - h->MiColStarts[i] + (1 << shift) - 1) >> shift); }
        av1->tile_info.tile_col_start_sb[h->TileCols] = (uint16_t)sbCols;
        st = 0;
        for (int i = 0; i < h->TileRows; i++) { av1->tile_info.tile_row_start_sb[i] = (uint16_t)st; st += (unsigned)((h->MiRowStarts[i + 1] - h->MiRowStarts[i] + (1 << shift) - 1) >> shift); }
        av1->tile_info.tile_row_start_sb[h->TileRows] = (uint16_t)sbRows;
    }
    for (int i = 0; i < ntiles && i < 256; i++) { av1->tile_info.tile_offset[i] = toff[i]; av1->tile_info.tile_size[i] = tsize[i]; }
    av1->pic_flags.use_128x128_superblock = s->use_128;
    av1->pic_flags.enable_filter_intra = s->enable_filter_intra;
    av1->pic_flags.enable_intra_edge_filter = s->enable_intra_edge_filter;
    av1->pic_flags.enable_interintra_compound = s->enable_interintra_compound;
    av1->pic_flags.enable_masked_compound = s->enable_masked_compound;
    av1->pic_flags.enable_dual_filter = s->enable_dual_filter;
    av1->pic_flags.enable_jnt_comp = s->enable_jnt_comp;
    av1->pic_flags.enable_ref_frame_mvs = s->enable_ref_frame_mvs;
    av1->pic_flags.enable_cdef = s->enable_cdef;
    av1->pic_flags.film_grain_params_present = s->film_grain;
    av1->pic_flags.disable_cdf_update = h->disable_cdf_update;
    av1->pic_flags.use_superres = h->use_superres;
    av1->pic_flags.allow_screen_content_tools = h->allow_screen_content_tools;
    av1->pic_flags.force_integer_mv = h->force_integer_mv;
    av1->pic_flags.allow_intrabc = h->allow_intrabc;
    av1->pic_flags.allow_high_precision_mv = h->allow_high_precision_mv;
    av1->pic_flags.is_motion_mode_switchable = h->is_motion_mode_switchable;
    av1->pic_flags.use_ref_frame_mvs = h->use_ref_frame_mvs;
    av1->pic_flags.disable_frame_end_update_cdf = h->disable_frame_end_update_cdf;
    av1->pic_flags.allow_warped_motion = h->allow_warped_motion;
    av1->pic_flags.reduced_tx_set = h->reduced_tx_set;
    av1->pic_flags.reference_select = h->reference_select;
    av1->pic_flags.skip_mode_present = h->skip_mode_present;
    av1->pic_flags.show_frame = h->show_frame;
    av1->pic_flags.showable_frame = h->showable_frame;
    av1->pic_flags.ref_frame_update = !!h->refresh_frame_flags;
    av1->color_config_flags.mono_chrome = s->mono;
    av1->color_config_flags.subsampling_x = s->subsampling_x;
    av1->color_config_flags.subsampling_y = s->subsampling_y;
    for (int i = 1; i < 8; i++) {
        av1->global_motion.gm_type[i] = (uint8_t)h->gm_type[i];
        for (int j = 0; j < 6; j++) av1->global_motion.gm_params[i][j] = h->gm_params[i][j];
    }
    av1->cur_id = (uint32_t)slot;
    for (int i = 0; i < 8; i++) av1->ref_frame_id_list[i] = ref_slot[i] >= 0 ? (uint32_t)ref_slot[i] : 0x7f;
    /* radeonsi: ref_frame_id_list[ref_frame_idx[i]]; intra frames: 0x7f (what the kernel ABI requires; radeonsi would name
     * whatever its VA ref_frame_idx[] holds, which the firmware does not read for intra frames) */
    for (int i = 0; i < 7; i++) av1->ref_frames[i].ref_id = h->FrameIsIntra ? 0x7f : av1->ref_frame_id_list[h->ref_frame_idx[i]];
    rvcn_dec_message_av1_t msg;
    memset(msg_out, 0, sizeof msg);
    const uint32_t n = build_av1_msg(&cb, &cmd, &msg);
    if (n != sizeof msg) return -1;
    memcpy(msg_out, &msg, sizeof msg);
    return 0;
}
