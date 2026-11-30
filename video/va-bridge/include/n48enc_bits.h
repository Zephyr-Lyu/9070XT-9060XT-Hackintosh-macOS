/* SPDX-License-Identifier: MIT
 * Navi48 hardware encoder, user side: parameter sets and slice header templates.
 *
 * The VCN firmware codes the slice data and fills the slice header from a TEMPLATE (Mesa radv_enc_slice_header*):
 * the parameter sets below and the template must describe the same stream, and both must match what the hardware
 * codes (Mesa ac_video.c / radv_video_patch_encode_session_parameters / radeon_enc_write_sps_hevc):
 *   H.264: pic_init_qp 26, one reference, no B pictures, frame_num 8 bits, picture order count type 2.
 *   HEVC:  CTB 64, min CB 8, TB 4..32, transform hierarchy depth 4 / 4, cu_qp_delta on (depth 0), init_qp 26,
 *          dependent_slice_segments_enabled 1, no temporal MVP, no PCM, no scaling lists, MaxNumMergeCand 5.
 */
#pragma once
#include <stddef.h>
#include <stdint.h>
#include "vcn_service_abi.h"

struct n48e_stream {
    uint32_t codec;              /* N48V_CODEC_H264_ENC / N48V_CODEC_HEVC_ENC */
    uint32_t width, height;      /* visible */
    uint32_t profile, level;     /* H.264: 66 / 77 / 100 and level_idc; HEVC: 1 / 2 and general_level_idc (0 = pick) */
    uint32_t fps_num, fps_den;   /* 0 = no timing information */
    uint32_t sar_w, sar_h;       /* 0 = unspecified */
    uint8_t colour;              /* 1 = write the colour description */
    uint8_t full_range, primaries, transfer, matrix;
    uint8_t sao;                 /* HEVC: sample adaptive offset on */
    uint8_t ref_idc_one;         /* H.264: every NAL header carries nal_ref_idc 1 (0x27 / 0x28 / 0x25 / 0x21: what AppleGVA's
                                  * export encoder accepts from a driver); otherwise 3 / 3 / 3 / 2 */
};

/* Fills profile-dependent defaults and a level that fits size and rate (when level is 0 / not valid). */
void n48e_stream_defaults(struct n48e_stream *);
uint32_t n48e_coded_width(const struct n48e_stream *);
uint32_t n48e_coded_height(const struct n48e_stream *);

/* Parameter sets as NAL units WITHOUT start code or length (emulation prevention applied). Return bytes, 0 = no room. */
size_t n48e_h264_sps(const struct n48e_stream *, uint8_t *out, size_t cap);
size_t n48e_h264_pps(const struct n48e_stream *, uint8_t *out, size_t cap);
size_t n48e_hevc_vps(const struct n48e_stream *, uint8_t *out, size_t cap);
size_t n48e_hevc_sps(const struct n48e_stream *, uint8_t *out, size_t cap);
size_t n48e_hevc_pps(const struct n48e_stream *, uint8_t *out, size_t cap);

/* The kernel CREATE record of this stream. */
void n48e_create(const struct n48e_stream *, struct n48v_create *);
/* Fills header[], inst[], misc[], deblock[] and poc of an ENCODE record for picture `index` of the sequence
 * (0 = the key picture; `key_count` = how many sequences were started before: the IDR identifier). */
void n48e_picture(const struct n48e_stream *, uint32_t index, uint32_t key_count, struct n48v_encode *);

/* Host check only: the slice header bits the firmware would assemble from a template (first slice, QP delta 0),
 * as a NAL unit without start code. Returns bytes. */
size_t n48e_simulate_header(const struct n48e_stream *, const struct n48v_encode *, uint8_t *out, size_t cap);

/* Development only (no hardware): a decodable H.264 Baseline picture made in software, WITHOUT start code: the key picture
 * is flat gray (Intra 16x16 DC, no residual), every other picture repeats it (all macroblocks skipped). The stream must have
 * profile 66. Returns bytes, 0 = no room. */
size_t n48e_fake_h264(const struct n48e_stream *, uint32_t index, uint32_t key_count, uint8_t *out, size_t cap);

/* HEVC slice segment header whose VALUES an external writer decided (Apple's HEVC hardware-encoder plug-in writes its own
 * VPS / SPS / PPS and hands the driver parsed structures): the template the firmware fills must say exactly this. */
struct n48e_hevc_ext {
    uint32_t nal_type, temporal_id_plus1, pps_id, slice_type;        /* slice_type: 0 B (refused), 1 P, 2 I */
    uint32_t extra_bits;                                              /* num_extra_slice_header_bits (zeros) */
    uint32_t poc_lsb, poc_bits;
    uint32_t rps_sps_flag, rps_idx, rps_count;                        /* SPS sets: index bits = ceil(log2(count)) */
    uint32_t rps_delta_minus1;                                        /* explicit set: ONE negative picture, used */
    uint32_t lt_present, lt_sps_count;                                /* long-term syntax present (no long-term pictures) */
    uint32_t five_minus_max_num_merge_cand;
    int32_t cb_qp_offset, cr_qp_offset, beta_offset_div2, tc_offset_div2;
    uint8_t no_output_of_prior_pics, output_flag_present, pic_output_flag, temporal_mvp_enabled, slice_temporal_mvp,
            sao_enabled, cabac_init_present, cabac_init_flag, chroma_offsets_present, deblock_override_enabled,
            deblock_override, deblock_disabled, loop_across_enabled, loop_across_flag;
};
/* Fills header[] and inst[] of an ENCODE record. Returns 0, or -1 when the header does not fit / is not codable. */
int n48e_hevc_ext_template(const struct n48e_hevc_ext *, struct n48v_encode *);
