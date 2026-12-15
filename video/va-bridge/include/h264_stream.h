#pragma once
#include <stddef.h>
#include <stdint.h>
#include "vcn_service_abi.h"

/* Internal Annex-B interface, NOT an AppleGVA ABI. Exactly one access unit per
 * prepare; the first includes SPS/PPS. No output sorting or retained history. */
struct n48_h264_picture {
    struct n48v_create config;
    struct n48v_decode request;
    uint8_t *bitstream;
    uint32_t bytes, slices;
    int32_t display_poc;
};
struct n48_h264;
struct n48_h264 *n48_h264_new(void);
void n48_h264_free(struct n48_h264 *);
int n48_h264_prepare(struct n48_h264 *, const uint8_t *, size_t,
                     const struct n48_h264_picture **);
/* Commit only after the service fence AND the output copy have succeeded. */
int n48_h264_commit(struct n48_h264 *);
void n48_h264_cancel(struct n48_h264 *);
int n48_create_valid(const struct n48v_create *);
int n48_create_req_valid(const struct n48v_create *);

/* Reviewer (16 Nov): parameter sets supplied as already-parsed fields (the
 * AppleGVA AVD payload carries parsed SPS / PPS, never the NAL bytes). The
 * scaling lists are raw syntax (presence / use-default flags, scan order);
 * the fall-back rules A (SPS) and B (PPS) are applied here. */
struct n48_scaling_in {
    int matrix_present;
    uint8_t present[8], use_default[8];
    uint8_t l4[6][16], l8[2][64];
};
struct n48_sps_in {
    unsigned id, profile, level, width_mbs, height_mbs, crop_right, crop_bottom;
    unsigned log2_frame_minus4, poc_type, log2_poc_minus4, refs, cycle;
    int delta_zero, gaps, direct8, nonref, topbottom, offset[256];
    struct n48_scaling_in scaling;
};
struct n48_pps_in {
    unsigned id, sps_id, flags, l0, l1; /* flags: the kernel ABI's PPS bits */
    int qp, qs, cq, cq2;
    struct n48_scaling_in scaling;
};
int n48_h264_inject(struct n48_h264 *, const struct n48_sps_in *, const struct n48_pps_in *);
