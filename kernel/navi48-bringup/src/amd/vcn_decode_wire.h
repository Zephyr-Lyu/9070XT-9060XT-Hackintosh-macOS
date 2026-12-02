// VCN46-BEGIN
/*
 * Copyright 2023 Advanced Micro Devices, Inc.
 *
 * Permission is hereby granted, free of charge, to any person obtaining a
 * copy of this software and associated documentation files (the "Software"),
 * to deal in the Software without restriction, including without limitation
 * the rights to use, copy, modify, merge, publish, distribute, sublicense,
 * and/or sell copies of the Software, and to permit persons to whom the
 * Software is furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.  IN NO EVENT SHALL
 * THE COPYRIGHT HOLDER(S) OR AUTHOR(S) BE LIABLE FOR ANY CLAIM, DAMAGES OR
 * OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE,
 * ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR
 * OTHER DEALINGS IN THE SOFTWARE.
 *
 */
// Wire structures copied from ref/mesa/ac_vcn_dec.h (f5cb8ee0). No compiler bitfields.
#pragma once
#include <stdint.h>
namespace n48vcn46 {
typedef struct rvcn_decode_buffer_s {
   unsigned int valid_buf_flag;
   unsigned int msg_buffer_address_hi;
   unsigned int msg_buffer_address_lo;
   unsigned int dpb_buffer_address_hi;
   unsigned int dpb_buffer_address_lo;
   unsigned int target_buffer_address_hi;
   unsigned int target_buffer_address_lo;
   unsigned int session_contex_buffer_address_hi;
   unsigned int session_contex_buffer_address_lo;
   unsigned int bitstream_buffer_address_hi;
   unsigned int bitstream_buffer_address_lo;
   unsigned int context_buffer_address_hi;
   unsigned int context_buffer_address_lo;
   unsigned int feedback_buffer_address_hi;
   unsigned int feedback_buffer_address_lo;
   unsigned int luma_hist_buffer_address_hi;
   unsigned int luma_hist_buffer_address_lo;
   unsigned int prob_tbl_buffer_address_hi;
   unsigned int prob_tbl_buffer_address_lo;
   unsigned int sclr_coeff_buffer_address_hi;
   unsigned int sclr_coeff_buffer_address_lo;
   unsigned int it_sclr_table_buffer_address_hi;
   unsigned int it_sclr_table_buffer_address_lo;
   unsigned int sclr_target_buffer_address_hi;
   unsigned int sclr_target_buffer_address_lo;
   unsigned int subsample_hi;
   unsigned int subsample_lo;
   unsigned int mpeg2_pic_param_buffer_address_hi;
   unsigned int mpeg2_pic_param_buffer_address_lo;
   unsigned int mpeg2_mb_control_buffer_address_hi;
   unsigned int mpeg2_mb_control_buffer_address_lo;
   unsigned int mpeg2_idct_coeff_buffer_address_hi;
   unsigned int mpeg2_idct_coeff_buffer_address_lo;
} rvcn_decode_buffer_t;

typedef struct rvcn_dec_message_index_s {
   unsigned int message_id;
   unsigned int offset;
   unsigned int size;
   unsigned int filled;
} rvcn_dec_message_index_t;

typedef struct rvcn_dec_message_header_s {
   unsigned int header_size;
   unsigned int total_size;
   unsigned int num_buffers;
   unsigned int msg_type;
   unsigned int stream_handle;
   unsigned int status_report_feedback_number;

   rvcn_dec_message_index_t index[1];
} rvcn_dec_message_header_t;

typedef struct rvcn_dec_message_create_s {
   unsigned int stream_type;
   unsigned int session_flags;
   unsigned int width_in_samples;
   unsigned int height_in_samples;
} rvcn_dec_message_create_t;

typedef struct rvcn_dec_message_decode_s {
   unsigned int stream_type;
   unsigned int decode_flags;
   unsigned int width_in_samples;
   unsigned int height_in_samples;

   unsigned int bsd_size;
   unsigned int dpb_size;
   unsigned int dt_size;
   unsigned int sct_size;
   unsigned int sc_coeff_size;
   unsigned int hw_ctxt_size;
   unsigned int sw_ctxt_size;
   unsigned int pic_param_size;
   unsigned int mb_cntl_size;
   unsigned int reserved0[4];
   unsigned int decode_buffer_flags;

   unsigned int db_pitch;
   unsigned int db_aligned_height;
   unsigned int db_tiling_mode;
   unsigned int db_swizzle_mode;
   unsigned int db_array_mode;
   unsigned int db_field_mode;
   unsigned int db_surf_tile_config;

   unsigned int dt_pitch;
   unsigned int dt_uv_pitch;
   unsigned int dt_tiling_mode;
   unsigned int dt_swizzle_mode;
   unsigned int dt_array_mode;
   unsigned int dt_field_mode;
   unsigned int dt_out_format;
   unsigned int dt_surf_tile_config;
   unsigned int dt_uv_surf_tile_config;
   unsigned int dt_luma_top_offset;
   unsigned int dt_luma_bottom_offset;
   unsigned int dt_chroma_top_offset;
   unsigned int dt_chroma_bottom_offset;
   unsigned int dt_chromaV_top_offset;
   unsigned int dt_chromaV_bottom_offset;

   unsigned int mif_wrc_en;
   unsigned int db_pitch_uv;

   unsigned char reserved1[20];
} rvcn_dec_message_decode_t;

typedef struct {
   unsigned short viewOrderIndex;
   unsigned short viewId;
   unsigned short numOfAnchorRefsInL0;
   unsigned short viewIdOfAnchorRefsInL0[15];
   unsigned short numOfAnchorRefsInL1;
   unsigned short viewIdOfAnchorRefsInL1[15];
   unsigned short numOfNonAnchorRefsInL0;
   unsigned short viewIdOfNonAnchorRefsInL0[15];
   unsigned short numOfNonAnchorRefsInL1;
   unsigned short viewIdOfNonAnchorRefsInL1[15];
} radeon_mvcElement_t;

typedef struct rvcn_dec_message_avc_s {
   unsigned int profile;
   unsigned int level;

   unsigned int sps_info_flags;
   unsigned int pps_info_flags;
   unsigned char chroma_format;
   unsigned char bit_depth_luma_minus8;
   unsigned char bit_depth_chroma_minus8;
   unsigned char log2_max_frame_num_minus4;

   unsigned char pic_order_cnt_type;
   unsigned char log2_max_pic_order_cnt_lsb_minus4;
   unsigned char num_ref_frames;
   unsigned char reserved_8bit;

   signed char pic_init_qp_minus26;
   signed char pic_init_qs_minus26;
   signed char chroma_qp_index_offset;
   signed char second_chroma_qp_index_offset;

   unsigned char num_slice_groups_minus1;
   unsigned char slice_group_map_type;
   unsigned char num_ref_idx_l0_active_minus1;
   unsigned char num_ref_idx_l1_active_minus1;

   unsigned short slice_group_change_rate_minus1;
   unsigned short reserved_16bit_1;

   unsigned char scaling_list_4x4[6][16];
   unsigned char scaling_list_8x8[2][64];

   unsigned int frame_num;
   unsigned int frame_num_list[16];
   int curr_field_order_cnt_list[2];
   int field_order_cnt_list[16][2];

   unsigned int decoded_pic_idx;
   unsigned int curr_pic_ref_frame_num;
   unsigned char ref_frame_list[16];

   unsigned int reserved[122];

   struct {
      unsigned int numViews;
      unsigned int viewId0;
      radeon_mvcElement_t mvcElements[1];
   } mvc;

   unsigned short non_existing_frame_flags;
   unsigned int used_for_reference_flags;
} rvcn_dec_message_avc_t;

typedef struct rvcn_dec_message_dynamic_dpb_t2_s {
    unsigned int dpbConfigFlags;
    unsigned int dpbLumaPitch;
    unsigned int dpbLumaAlignedHeight;
    unsigned int dpbLumaAlignedSize;
    unsigned int dpbChromaPitch;
    unsigned int dpbChromaAlignedHeight;
    unsigned int dpbChromaAlignedSize;
    unsigned int dpbArraySize;

    unsigned int dpbCurrLo;
    unsigned int dpbCurrHi;
    unsigned int dpbAddrLo[16];
    unsigned int dpbAddrHi[16];
} rvcn_dec_message_dynamic_dpb_t2_t;

typedef struct rvcn_dec_message_drm_s {
   unsigned int	drm_key[4];
   unsigned int	drm_counter[4];
   unsigned int	drm_wrapped_key[4];
   unsigned int	drm_offset;
   unsigned int	drm_cmd;
   unsigned int	drm_cntl;
   unsigned int	drm_max_res;
   unsigned int	drm_subsample_size;
} rvcn_dec_message_drm_t;

typedef struct rvcn_dec_message_drm_keyblob_s {
   unsigned int contentKey[4];
   unsigned int policyIndex;
   unsigned int policyArray[32];
   unsigned int signature[4];
} rvcn_dec_message_drm_keyblob_t;

typedef struct rvcn_dec_avc_its_s {
   unsigned char scaling_list_4x4[6][16];
   unsigned char scaling_list_8x8[2][64];
} rvcn_dec_avc_its_t;
// REVIEW 939-BEGIN: VP9, same source file (ac_vcn_dec.h f5cb8ee0). The probability / segment buffer is written out flat
// (the source wraps its two halves in unions of 2304 and 256 bytes).
typedef struct rvcn_dec_message_vp9_s {
   unsigned int frame_header_flags;

   unsigned char frame_context_idx;
   unsigned char reset_frame_context;

   unsigned char curr_pic_idx;
   unsigned char interp_filter;

   unsigned char filter_level;
   unsigned char sharpness_level;
   unsigned char lf_adj_level[8][4][2];
   unsigned char base_qindex;
   signed char y_dc_delta_q;
   signed char uv_ac_delta_q;
   signed char uv_dc_delta_q;

   unsigned char log2_tile_cols;
   unsigned char log2_tile_rows;
   unsigned char tx_mode;
   unsigned char reference_mode;
   unsigned char chroma_format;

   unsigned char ref_frame_map[8];

   unsigned char frame_refs[3];
   unsigned char ref_frame_sign_bias[3];
   unsigned char frame_to_show;
   unsigned char bit_depth_luma_minus8;
   unsigned char bit_depth_chroma_minus8;

   unsigned char p010_mode;
   unsigned char msb_mode;
   unsigned char luma_10to8;
   unsigned char chroma_10to8;

   unsigned int vp9_frame_size;
   unsigned int compressed_header_size;
   unsigned int uncompressed_header_size;
   unsigned char reserved[2];
} rvcn_dec_message_vp9_t;

typedef struct rvcn_dec_vp9_nmv_ctx_mask_s {
   unsigned short classes_mask[2];
   unsigned short bits_mask[2];
   unsigned char joints_mask;
   unsigned char sign_mask[2];
   unsigned char class0_mask[2];
   unsigned char class0_fp_mask[2];
   unsigned char fp_mask[2];
   unsigned char class0_hp_mask[2];
   unsigned char hp_mask[2];
   unsigned char reserve[11];
} rvcn_dec_vp9_nmv_ctx_mask_t;

typedef struct rvcn_dec_vp9_nmv_component_s {
   unsigned char sign;
   unsigned char classes[10];
   unsigned char class0[1];
   unsigned char bits[10];
   unsigned char class0_fp[2][3];
   unsigned char fp[3];
   unsigned char class0_hp;
   unsigned char hp;
} rvcn_dec_vp9_nmv_component_t;

typedef struct rvcn_dec_vp9_probs_s {
   rvcn_dec_vp9_nmv_ctx_mask_t nmvc_mask;
   unsigned char coef_probs[4][2][2][6][6][3];
   unsigned char y_mode_prob[4][9];
   unsigned char uv_mode_prob[10][9];
   unsigned char single_ref_prob[5][2];
   unsigned char switchable_interp_prob[4][2];
   unsigned char partition_prob[16][3];
   unsigned char inter_mode_probs[7][3];
   unsigned char mbskip_probs[3];
   unsigned char intra_inter_prob[4];
   unsigned char comp_inter_prob[5];
   unsigned char comp_ref_prob[5];
   unsigned char tx_probs_32x32[2][3];
   unsigned char tx_probs_16x16[2][2];
   unsigned char tx_probs_8x8[2][1];
   unsigned char mv_joints[3];
   rvcn_dec_vp9_nmv_component_t mv_comps[2];
} rvcn_dec_vp9_probs_t;

typedef struct rvcn_dec_vp9_probs_segment_s {
   unsigned char probs_data[2304];      /* rvcn_dec_vp9_probs_t */
   unsigned int feature_data[8];
   unsigned char tree_probs[7];
   unsigned char pred_probs[3];
   unsigned char abs_delta;
   unsigned char feature_mask[8];
   unsigned char unused[205];
} rvcn_dec_vp9_probs_segment_t;
static_assert(sizeof(rvcn_dec_message_vp9_t)==120&&sizeof(rvcn_dec_vp9_probs_t)<=2304&&sizeof(rvcn_dec_vp9_probs_segment_t)==2560,"Mesa VP9 wire layout");
// REVIEW 939-END
// REVIEW 941-BEGIN: HEVC, same source file (ac_vcn_dec.h f5cb8ee0).
typedef struct rvcn_dec_message_hevc_s {
   unsigned int sps_info_flags;
   unsigned int pps_info_flags;
   unsigned char chroma_format;
   unsigned char bit_depth_luma_minus8;
   unsigned char bit_depth_chroma_minus8;
   unsigned char log2_max_pic_order_cnt_lsb_minus4;

   unsigned char sps_max_dec_pic_buffering_minus1;
   unsigned char log2_min_luma_coding_block_size_minus3;
   unsigned char log2_diff_max_min_luma_coding_block_size;
   unsigned char log2_min_transform_block_size_minus2;

   unsigned char log2_diff_max_min_transform_block_size;
   unsigned char max_transform_hierarchy_depth_inter;
   unsigned char max_transform_hierarchy_depth_intra;
   unsigned char pcm_sample_bit_depth_luma_minus1;

   unsigned char pcm_sample_bit_depth_chroma_minus1;
   unsigned char log2_min_pcm_luma_coding_block_size_minus3;
   unsigned char log2_diff_max_min_pcm_luma_coding_block_size;
   unsigned char num_extra_slice_header_bits;

   unsigned char num_short_term_ref_pic_sets;
   unsigned char num_long_term_ref_pic_sps;
   unsigned char num_ref_idx_l0_default_active_minus1;
   unsigned char num_ref_idx_l1_default_active_minus1;

   signed char pps_cb_qp_offset;
   signed char pps_cr_qp_offset;
   signed char pps_beta_offset_div2;
   signed char pps_tc_offset_div2;

   unsigned char diff_cu_qp_delta_depth;
   unsigned char num_tile_columns_minus1;
   unsigned char num_tile_rows_minus1;
   unsigned char log2_parallel_merge_level_minus2;

   unsigned short column_width_minus1[19];
   unsigned short row_height_minus1[21];

   signed char init_qp_minus26;
   unsigned char num_delta_pocs_ref_rps_idx;
   unsigned char curr_idx;
   unsigned char reserved[1];
   int curr_poc;
   unsigned char ref_pic_list[16];
   int poc_list[16];
   unsigned char ref_pic_set_st_curr_before[8];
   unsigned char ref_pic_set_st_curr_after[8];
   unsigned char ref_pic_set_lt_curr[8];

   unsigned char ucScalingListDCCoefSizeID2[6];
   unsigned char ucScalingListDCCoefSizeID3[2];

   unsigned char highestTid;
   unsigned char isNonRef;

   unsigned char p010_mode;
   unsigned char msb_mode;
   unsigned char luma_10to8;
   unsigned char chroma_10to8;

   unsigned char hevc_reserved[2];

   unsigned char direct_reflist[2][15];
   unsigned int st_rps_bits;
   unsigned char reserved_1[15];
} rvcn_dec_message_hevc_t;

typedef struct rvcn_dec_hevc_its_s {
   unsigned char scaling_list_4x4[6][16];
   unsigned char scaling_list_8x8[6][64];
   unsigned char scaling_list_16x16[6][64];
   unsigned char scaling_list_32x32[2][64];
} rvcn_dec_hevc_its_t;
static_assert(sizeof(rvcn_dec_message_hevc_t)==0x128&&sizeof(rvcn_dec_hevc_its_t)==992,"Mesa HEVC wire layout");
// REVIEW 941-END
// 0.1.91 AV1-BEGIN: AV1 (VCN 5.0 = Mesa av1 VER_2), from Mesa 26.2.5 (969dd91c) src/amd/common/ac_vcn_dec.h
// (Copyright 2017 Advanced Micro Devices, Inc., SPDX-License-Identifier: MIT) and, for the frame context, ac_vcn_av1_default.h
// (Copyright 2020 Advanced Micro Devices, Inc., SPDX-License-Identifier: MIT; its array bounds written out as numbers). The
// unions of rvcn_dec_av1_segment_fg_t are written out flat. Every field offset is checked against Mesa's own header on the
// host (tests/av1/av1_test.sh).
typedef enum {
   RVCN_DEC_AV1_IDENTITY = 0,
   RVCN_DEC_AV1_TRANSLATION = 1,
   RVCN_DEC_AV1_ROTZOOM = 2,
   RVCN_DEC_AV1_AFFINE = 3,
   RVCN_DEC_AV1_HORTRAPEZOID = 4,
   RVCN_DEC_AV1_VERTRAPEZOID = 5,
   RVCN_DEC_AV1_HOMOGRAPHY = 6,
   RVCN_DEC_AV1_TRANS_TYPES = 7,
} rvcn_dec_transformation_type_e;

typedef struct {
   rvcn_dec_transformation_type_e wmtype;
   int wmmat[8];
   short alpha, beta, gamma, delta;
} rvcn_dec_warped_motion_params_t;

typedef struct {
   unsigned char apply_grain;
   unsigned char scaling_points_y[14][2];
   unsigned char num_y_points;
   unsigned char scaling_points_cb[10][2];
   unsigned char num_cb_points;
   unsigned char scaling_points_cr[10][2];
   unsigned char num_cr_points;
   unsigned char scaling_shift;
   unsigned char ar_coeff_lag;
   signed char ar_coeffs_y[24];
   signed char ar_coeffs_cb[25];
   signed char ar_coeffs_cr[25];
   unsigned char ar_coeff_shift;
   unsigned char cb_mult;
   unsigned char cb_luma_mult;
   unsigned short cb_offset;
   unsigned char cr_mult;
   unsigned char cr_luma_mult;
   unsigned short cr_offset;
   unsigned char overlap_flag;
   unsigned char clip_to_restricted_range;
   unsigned char bit_depth_minus_8;
   unsigned char chroma_scaling_from_luma;
   unsigned char grain_scale_shift;
   unsigned short random_seed;
} rvcn_dec_film_grain_params_t;

typedef struct rvcn_dec_av1_tile_info_s {
   unsigned int offset;
   unsigned int size;
} rvcn_dec_av1_tile_info_t;

typedef struct rvcn_dec_message_av1_s {
   unsigned int frame_header_flags;
   unsigned int current_frame_id;
   unsigned int frame_offset;

   unsigned char profile;
   unsigned char is_annexb;
   unsigned char frame_type;
   unsigned char primary_ref_frame;
   unsigned char curr_pic_idx;

   unsigned char sb_size;
   unsigned char interp_filter;
   unsigned char filter_level[2];
   unsigned char filter_level_u;
   unsigned char filter_level_v;
   unsigned char sharpness_level;
   signed char ref_deltas[8];
   signed char mode_deltas[2];
   unsigned char base_qindex;
   signed char y_dc_delta_q;
   signed char u_dc_delta_q;
   signed char v_dc_delta_q;
   signed char u_ac_delta_q;
   signed char v_ac_delta_q;
   signed char qm_y;
   signed char qm_u;
   signed char qm_v;
   signed char delta_q_res;
   signed char delta_lf_res;

   unsigned char tile_cols;
   unsigned char tile_rows;
   unsigned char tx_mode;
   unsigned char reference_mode;
   unsigned char chroma_format;
   unsigned int tile_size_bytes;
   unsigned int context_update_tile_id;
   unsigned int tile_col_start_sb[65];
   unsigned int tile_row_start_sb[65];
   unsigned int max_width;
   unsigned int max_height;
   unsigned int width;
   unsigned int height;
   unsigned int superres_upscaled_width;
   unsigned char superres_scale_denominator;
   unsigned char order_hint_bits;

   unsigned char ref_frame_map[8];
   unsigned int ref_frame_offset[8];
   unsigned char frame_refs[7];
   unsigned char ref_frame_sign_bias[7];

   unsigned char bit_depth_luma_minus8;
   unsigned char bit_depth_chroma_minus8;

   int feature_data[8][8];
   unsigned char feature_mask[8];

   unsigned char cdef_damping;
   unsigned char cdef_bits;
   unsigned short cdef_strengths[16];
   unsigned short cdef_uv_strengths[16];
   unsigned char frame_restoration_type[3];
   unsigned char log2_restoration_unit_size_minus5[3];

   unsigned char p010_mode;
   unsigned char msb_mode;
   unsigned char luma_10to8;
   unsigned char chroma_10to8;
   unsigned char preskip_segid;
   unsigned char last_active_segid;
   unsigned char seg_lossless_flag;
   unsigned char coded_lossless;
   rvcn_dec_film_grain_params_t film_grain;
   unsigned int uncompressed_header_size;
   rvcn_dec_warped_motion_params_t global_motion[8];
   rvcn_dec_av1_tile_info_t tile_info[256];
   unsigned char reserved[3];
   unsigned int av1_intrabc_workaround;
} rvcn_dec_message_av1_t;

typedef struct rvcn_dec_av1_fg_init_buf_s {
   short luma_grain_block[64][96];
   short cb_grain_block[32][48];
   short cr_grain_block[32][48];
   short scaling_lut_y[256];
   short scaling_lut_cb[256];
   short scaling_lut_cr[256];
   unsigned short temp_tile_left_seed[256];
} rvcn_dec_av1_fg_init_buf_t;

typedef struct rvcn_dec_av1_segment_fg_s {
   unsigned char feature_data[128];     /* seg.feature_data (union segment_data[256]) */
   unsigned char feature_mask[8];       /* seg.feature_mask */
   unsigned char segment_unused[120];   /* rest of segment_data[256] */
   rvcn_dec_av1_fg_init_buf_t fg_buf;
} rvcn_dec_av1_segment_fg_t;

/* ac_vcn_av1_default.h rvcn_av1_vcn4_frame_context_t (the frame-context layout of av1 VER_1 / VER_2). */
typedef struct rvcn_av1_vcn4_frame_contexts {
   uint16_t txb_skip_cdf[5][13][3];
   uint16_t eob_extra_cdf[5][2][9][3];
   uint16_t dc_sign_cdf[2][3][3];
   uint16_t newmv_cdf[6][3];
   uint16_t zeromv_cdf[2][3];
   uint16_t refmv_cdf[6][3];
   uint16_t drl_cdf[3][3];
   uint16_t compound_type_cdf[22][3];
   uint16_t interintra_cdf[4][3];
   uint16_t wedge_interintra_cdf[22][3];
   uint16_t obmc_cdf[22][3];
   uint16_t comp_inter_cdf[5][3];
   uint16_t single_ref_cdf[3][6][3];
   uint16_t comp_ref_type_cdf[5][3];
   uint16_t uni_comp_ref_cdf[3][3][3];
   uint16_t comp_ref_cdf[3][3][3];
   uint16_t comp_bwdref_cdf[3][2][3];
   uint16_t txfm_partition_cdf[21][3];
   uint16_t skip_mode_cdfs[3][3];
   uint16_t skip_cdfs[3][3];
   uint16_t intra_inter_cdf[4][3];
   uint16_t palette_y_mode_cdf[9][3][3];
   uint16_t palette_uv_mode_cdf[2][3];
   uint16_t filter_intra_cdfs[22][3];
   uint16_t wiener_restore_cdf[3];
   uint16_t sgrproj_restore_cdf[3];
   uint16_t intrabc_cdf[3];
   uint16_t nmvc_0_sign_cdf[3];
   uint16_t nmvc_0_class0_hp_cdf[3];
   uint16_t nmvc_0_hp_cdf[3];
   uint16_t nmvc_0_class0_cdf[3];
   uint16_t nmvc_0_bits_cdf[10][3];
   uint16_t nmvc_1_sign_cdf[3];
   uint16_t nmvc_1_class0_hp_cdf[3];
   uint16_t nmvc_1_hp_cdf[3];
   uint16_t nmvc_1_class0_cdf[3];
   uint16_t nmvc_1_bits_cdf[10][3];
   uint16_t ndvc_0_sign_cdf[3];
   uint16_t ndvc_0_class0_hp_cdf[3];
   uint16_t ndvc_0_hp_cdf[3];
   uint16_t ndvc_0_class0_cdf[3];
   uint16_t ndvc_0_bits_cdf[10][3];
   uint16_t ndvc_1_sign_cdf[3];
   uint16_t ndvc_1_class0_hp_cdf[3];
   uint16_t ndvc_1_hp_cdf[3];
   uint16_t ndvc_1_class0_cdf[3];
   uint16_t ndvc_1_bits_cdf[10][3];
   uint16_t pred_cdf[3][3];
   uint16_t compound_index_cdf[6][3];
   uint16_t comp_group_idx_cdf[6][3];
   uint16_t reserve0[8];
   uint16_t coeff_base_eob_cdf[5][2][4][4];
   uint16_t motion_mode_cdf[22][4];
   uint16_t switchable_restore_cdf[4];
   uint16_t switchable_interp_cdf[16][4];
   uint16_t tx_size_cdf[4][3][4];
   uint16_t reserve1[4];
   uint16_t coeff_base_cdf[5][2][42][5];
   uint16_t coeff_br_cdf[5][2][21][5];
   uint16_t interintra_mode_cdf[4][5];
   uint16_t delta_q_cdf[5];
   uint16_t delta_lf_multi_cdf[4][5];
   uint16_t delta_lf_cdf[5];
   uint16_t nmvc_joints_cdf[5];
   uint16_t nmvc_0_class0_fp_cdf[2][5];
   uint16_t nmvc_0_fp_cdf[5];
   uint16_t nmvc_1_class0_fp_cdf[2][5];
   uint16_t nmvc_1_fp_cdf[5];
   uint16_t ndvc_joints_cdf[5];
   uint16_t ndvc_0_class0_fp_cdf[2][5];
   uint16_t ndvc_0_fp_cdf[5];
   uint16_t ndvc_1_class0_fp_cdf[2][5];
   uint16_t ndvc_1_fp_cdf[5];
   uint16_t reserve2[10];
   uint16_t eob_flag_cdf16[2][2][6];
   uint16_t filter_intra_mode_cdf[6];
   uint16_t eob_flag_cdf32[2][2][7];
   uint16_t eob_flag_cdf64[2][2][8];
   uint16_t palette_y_size_cdf[9][8];
   uint16_t palette_uv_size_cdf[9][8];
   uint16_t angle_delta_cdf[8][8];
   uint16_t reserve3[6];
   uint16_t eob_flag_cdf128[2][2][9];
   uint16_t inter_compound_mode_cdf[8][9];
   uint16_t palette_y_color_index_cdf[7][5][9];
   uint16_t palette_uv_color_index_cdf[7][5][9];
   uint16_t cfl_sign_cdf[9];
   uint16_t tree_cdf[9];
   uint16_t spatial_pred_seg_cdf[3][9];
   uint16_t reserve4[1];
   uint16_t eob_flag_cdf256[2][2][10];
   uint16_t eob_flag_cdf512[2][2][11];
   uint16_t partition_cdf[20][11];
   uint16_t eob_flag_cdf1024[2][2][12];
   uint16_t nmvc_0_classes_cdf[12];
   uint16_t nmvc_1_classes_cdf[12];
   uint16_t ndvc_0_classes_cdf[12];
   uint16_t ndvc_1_classes_cdf[12];
   uint16_t y_mode_cdf[4][14];
   uint16_t kf_y_cdf[5][5][14];
   uint16_t reserve5[10];
   uint16_t uv_mode_cdf[2][13][15];
   uint16_t reserve6[10];
   uint16_t wedge_idx_cdf[22][17];
   uint16_t intra_ext_tx_cdf[2][4][13][17];
   uint16_t inter_ext_tx_cdf[3][4][17];
   uint16_t cfl_alpha_cdf[6][17];
} rvcn_av1_vcn4_frame_context_t;
static_assert(sizeof(rvcn_dec_warped_motion_params_t)==44&&sizeof(rvcn_dec_film_grain_params_t)==166&&sizeof(rvcn_dec_av1_tile_info_t)==8,"Mesa AV1 wire layout (parts)");
static_assert(sizeof(rvcn_dec_message_av1_t)==3584&&sizeof(rvcn_dec_av1_fg_init_buf_t)==20480&&sizeof(rvcn_dec_av1_segment_fg_t)==20736&&
 sizeof(rvcn_av1_vcn4_frame_context_t)==19552,"Mesa AV1 wire layout");
// 0.1.91 AV1-END
}
// VCN46-END
