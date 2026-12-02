/* SPDX-License-Identifier: MIT
 * The AV1 parser's record of the sequence and the current frame header (include/av1_stream.h); no wire types here, so
 * host tests can use it next to Mesa's own headers.
 */
#pragma once
#include <stdint.h>

struct n48_av1_seq_info {
    uint32_t valid, profile, bit_depth, mono, subsampling_x, subsampling_y, max_width, max_height, film_grain, still,
        reduced_still, use_128, enable_superres, order_hint_bits;
    uint32_t enable_filter_intra, enable_intra_edge_filter, enable_interintra_compound, enable_masked_compound,
        enable_dual_filter, enable_jnt_comp, enable_ref_frame_mvs, enable_cdef, enable_restoration, enable_warped_motion;
};

/* Every effective value of the current frame header (the parser's own record: what Mesa's ac_video_dec_av1 is filled from).
 * Exposed for host tests; not an ABI. */
struct n48_av1_grain {
    int apply_grain, grain_seed, update_grain, film_grain_params_ref_idx;
    int num_y_points, point_y_value[16], point_y_scaling[16];
    int chroma_scaling_from_luma;
    int num_cb_points, point_cb_value[16], point_cb_scaling[16];
    int num_cr_points, point_cr_value[16], point_cr_scaling[16];
    int grain_scaling_minus_8, ar_coeff_lag;
    int ar_coeffs_y_plus_128[24], ar_coeffs_cb_plus_128[25], ar_coeffs_cr_plus_128[25];
    int ar_coeff_shift_minus_6, grain_scale_shift;
    int cb_mult, cb_luma_mult, cb_offset, cr_mult, cr_luma_mult, cr_offset;
    int overlap_flag, clip_to_restricted_range;
};
struct n48_av1_hdr {
    int show_existing_frame, frame_to_show_map_idx;
    int frame_type, FrameIsIntra, show_frame, showable_frame, error_resilient_mode;
    int disable_cdf_update, allow_screen_content_tools, force_integer_mv;
    int current_frame_id, frame_size_override_flag, order_hint, primary_ref_frame;
    int refresh_frame_flags;
    int FrameWidth, FrameHeight, UpscaledWidth, RenderWidth, RenderHeight;
    int use_superres, SuperresDenom, MiCols, MiRows;
    int allow_intrabc, frame_refs_short_signaling, ref_frame_idx[7];
    int allow_high_precision_mv, is_filter_switchable, interpolation_filter;
    int is_motion_mode_switchable, use_ref_frame_mvs;
    int OrderHints[8], RefFrameSignBias[8];
    int disable_frame_end_update_cdf;
    int uniform_tile_spacing_flag, TileColsLog2, TileRowsLog2, TileCols, TileRows;
    int MiColStarts[65], MiRowStarts[65];
    int context_update_tile_id, TileSizeBytes;
    int base_q_idx, DeltaQYDc, diff_uv_delta, DeltaQUDc, DeltaQUAc, DeltaQVDc, DeltaQVAc;
    int using_qmatrix, qm_y, qm_u, qm_v;
    int segmentation_enabled, segmentation_update_map, segmentation_temporal_update, segmentation_update_data;
    int FeatureEnabled[8][8], FeatureData[8][8];
    int delta_q_present, delta_q_res, delta_lf_present, delta_lf_res, delta_lf_multi;
    int CodedLossless, AllLossless;
    int loop_filter_level[4], loop_filter_sharpness, loop_filter_delta_enabled, loop_filter_delta_update;
    int loop_filter_ref_deltas[8], loop_filter_mode_deltas[2];
    int CdefDamping, cdef_bits, cdef_y_pri[8], cdef_y_sec[8], cdef_uv_pri[8], cdef_uv_sec[8];
    int FrameRestorationType[3], LoopRestorationSize[3], lr_unit_shift, lr_uv_shift;
    int TxMode, reference_select, skip_mode_present, allow_warped_motion, reduced_tx_set;
    int gm_type[8], gm_params[8][6];
    struct n48_av1_grain film_grain;
};

