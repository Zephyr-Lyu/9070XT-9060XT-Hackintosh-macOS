/* Every field of the AV1 wire structures, for tests/av1_wire_test.c (ours) and tests/av1_wire_mesa.c (Mesa's header). */
#pragma once
#include <stddef.h>
#define WIRE_M(F) \
 F(rvcn_dec_message_av1_t, frame_header_flags) F(rvcn_dec_message_av1_t, current_frame_id) F(rvcn_dec_message_av1_t, frame_offset) \
 F(rvcn_dec_message_av1_t, profile) F(rvcn_dec_message_av1_t, is_annexb) F(rvcn_dec_message_av1_t, frame_type) \
 F(rvcn_dec_message_av1_t, primary_ref_frame) F(rvcn_dec_message_av1_t, curr_pic_idx) F(rvcn_dec_message_av1_t, sb_size) \
 F(rvcn_dec_message_av1_t, interp_filter) F(rvcn_dec_message_av1_t, filter_level) F(rvcn_dec_message_av1_t, filter_level_u) \
 F(rvcn_dec_message_av1_t, filter_level_v) F(rvcn_dec_message_av1_t, sharpness_level) F(rvcn_dec_message_av1_t, ref_deltas) \
 F(rvcn_dec_message_av1_t, mode_deltas) F(rvcn_dec_message_av1_t, base_qindex) F(rvcn_dec_message_av1_t, y_dc_delta_q) \
 F(rvcn_dec_message_av1_t, u_dc_delta_q) F(rvcn_dec_message_av1_t, v_dc_delta_q) F(rvcn_dec_message_av1_t, u_ac_delta_q) \
 F(rvcn_dec_message_av1_t, v_ac_delta_q) F(rvcn_dec_message_av1_t, qm_y) F(rvcn_dec_message_av1_t, qm_u) F(rvcn_dec_message_av1_t, qm_v) \
 F(rvcn_dec_message_av1_t, delta_q_res) F(rvcn_dec_message_av1_t, delta_lf_res) F(rvcn_dec_message_av1_t, tile_cols) \
 F(rvcn_dec_message_av1_t, tile_rows) F(rvcn_dec_message_av1_t, tx_mode) F(rvcn_dec_message_av1_t, reference_mode) \
 F(rvcn_dec_message_av1_t, chroma_format) F(rvcn_dec_message_av1_t, tile_size_bytes) F(rvcn_dec_message_av1_t, context_update_tile_id) \
 F(rvcn_dec_message_av1_t, tile_col_start_sb) F(rvcn_dec_message_av1_t, tile_row_start_sb) F(rvcn_dec_message_av1_t, max_width) \
 F(rvcn_dec_message_av1_t, max_height) F(rvcn_dec_message_av1_t, width) F(rvcn_dec_message_av1_t, height) \
 F(rvcn_dec_message_av1_t, superres_upscaled_width) F(rvcn_dec_message_av1_t, superres_scale_denominator) \
 F(rvcn_dec_message_av1_t, order_hint_bits) F(rvcn_dec_message_av1_t, ref_frame_map) F(rvcn_dec_message_av1_t, ref_frame_offset) \
 F(rvcn_dec_message_av1_t, frame_refs) F(rvcn_dec_message_av1_t, ref_frame_sign_bias) F(rvcn_dec_message_av1_t, bit_depth_luma_minus8) \
 F(rvcn_dec_message_av1_t, bit_depth_chroma_minus8) F(rvcn_dec_message_av1_t, feature_data) F(rvcn_dec_message_av1_t, feature_mask) \
 F(rvcn_dec_message_av1_t, cdef_damping) F(rvcn_dec_message_av1_t, cdef_bits) F(rvcn_dec_message_av1_t, cdef_strengths) \
 F(rvcn_dec_message_av1_t, cdef_uv_strengths) F(rvcn_dec_message_av1_t, frame_restoration_type) \
 F(rvcn_dec_message_av1_t, log2_restoration_unit_size_minus5) F(rvcn_dec_message_av1_t, p010_mode) F(rvcn_dec_message_av1_t, msb_mode) \
 F(rvcn_dec_message_av1_t, luma_10to8) F(rvcn_dec_message_av1_t, chroma_10to8) F(rvcn_dec_message_av1_t, preskip_segid) \
 F(rvcn_dec_message_av1_t, last_active_segid) F(rvcn_dec_message_av1_t, seg_lossless_flag) F(rvcn_dec_message_av1_t, coded_lossless) \
 F(rvcn_dec_message_av1_t, film_grain) F(rvcn_dec_message_av1_t, uncompressed_header_size) F(rvcn_dec_message_av1_t, global_motion) \
 F(rvcn_dec_message_av1_t, global_motion[1].wmmat) F(rvcn_dec_message_av1_t, global_motion[7].delta) \
 F(rvcn_dec_message_av1_t, tile_info) F(rvcn_dec_message_av1_t, tile_info[255].size) F(rvcn_dec_message_av1_t, reserved) \
 F(rvcn_dec_message_av1_t, av1_intrabc_workaround) \
 F(rvcn_dec_film_grain_params_t, apply_grain) F(rvcn_dec_film_grain_params_t, scaling_points_y) F(rvcn_dec_film_grain_params_t, num_y_points) \
 F(rvcn_dec_film_grain_params_t, scaling_points_cb) F(rvcn_dec_film_grain_params_t, num_cb_points) \
 F(rvcn_dec_film_grain_params_t, scaling_points_cr) F(rvcn_dec_film_grain_params_t, num_cr_points) \
 F(rvcn_dec_film_grain_params_t, scaling_shift) F(rvcn_dec_film_grain_params_t, ar_coeff_lag) F(rvcn_dec_film_grain_params_t, ar_coeffs_y) \
 F(rvcn_dec_film_grain_params_t, ar_coeffs_cb) F(rvcn_dec_film_grain_params_t, ar_coeffs_cr) F(rvcn_dec_film_grain_params_t, ar_coeff_shift) \
 F(rvcn_dec_film_grain_params_t, cb_mult) F(rvcn_dec_film_grain_params_t, cb_luma_mult) F(rvcn_dec_film_grain_params_t, cb_offset) \
 F(rvcn_dec_film_grain_params_t, cr_mult) F(rvcn_dec_film_grain_params_t, cr_luma_mult) F(rvcn_dec_film_grain_params_t, cr_offset) \
 F(rvcn_dec_film_grain_params_t, overlap_flag) F(rvcn_dec_film_grain_params_t, clip_to_restricted_range) \
 F(rvcn_dec_film_grain_params_t, bit_depth_minus_8) F(rvcn_dec_film_grain_params_t, chroma_scaling_from_luma) \
 F(rvcn_dec_film_grain_params_t, grain_scale_shift) F(rvcn_dec_film_grain_params_t, random_seed) \
 F(rvcn_dec_warped_motion_params_t, wmtype) F(rvcn_dec_warped_motion_params_t, wmmat) F(rvcn_dec_warped_motion_params_t, alpha) \
 F(rvcn_dec_warped_motion_params_t, beta) F(rvcn_dec_warped_motion_params_t, gamma) F(rvcn_dec_warped_motion_params_t, delta) \
 F(rvcn_dec_av1_tile_info_t, offset) F(rvcn_dec_av1_tile_info_t, size) \
 F(rvcn_dec_av1_fg_init_buf_t, luma_grain_block) F(rvcn_dec_av1_fg_init_buf_t, cb_grain_block) F(rvcn_dec_av1_fg_init_buf_t, cr_grain_block) \
 F(rvcn_dec_av1_fg_init_buf_t, scaling_lut_y) F(rvcn_dec_av1_fg_init_buf_t, scaling_lut_cb) F(rvcn_dec_av1_fg_init_buf_t, scaling_lut_cr) \
 F(rvcn_dec_av1_fg_init_buf_t, temp_tile_left_seed) \
 F(rvcn_dec_av1_segment_fg_t, seg.feature_data) F(rvcn_dec_av1_segment_fg_t, seg.feature_mask) F(rvcn_dec_av1_segment_fg_t, segment_data) \
 F(rvcn_dec_av1_segment_fg_t, fg_buf) F(rvcn_dec_av1_segment_fg_t, fg_buf.temp_tile_left_seed)
#define WIRE_T(T) T(rvcn_dec_message_av1_t) T(rvcn_dec_film_grain_params_t) T(rvcn_dec_warped_motion_params_t) \
 T(rvcn_dec_av1_tile_info_t) T(rvcn_dec_av1_fg_init_buf_t) T(rvcn_dec_av1_segment_fg_t) T(rvcn_dec_transformation_type_e)
#define WIRE_OFF(S, m) offsetof(S, m), sizeof(((S *)0)->m),
#define WIRE_NAME(S, m) #S "." #m,
#define WIRE_SIZE(S) sizeof(S), _Alignof(S),
#define WIRE_TNAME(S) #S,
