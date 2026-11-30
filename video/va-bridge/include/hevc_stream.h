/* SPDX-License-Identifier: MIT
 * HEVC Main picture state for the Navi48 kernel VCN service (kernel 0.0.941+). The caller supplies what the parameter
 * sets and the slice header say (already parsed; in the VideoToolbox bridge AppleGVA has parsed them); this code keeps
 * the decoded picture buffer (session slots by picture order count), applies the reference picture set and fills the
 * kernel's picture request. The firmware parses the slice headers and the slice data.
 */
#pragma once
#include "vcn_service_abi.h"
#include <stddef.h>
#include <stdint.h>

struct n48_hevc_in {
    struct n48v_hevc pic;   /* parameter-set fields filled in; slot / poc / refs / set arrays are written by n48_hevc_prepare */
    uint32_t width, height; /* visible picture */
    int32_t poc;            /* PicOrderCntVal */
    uint32_t max_poc_lsb;   /* 1 << log2_max_pic_order_cnt_lsb */
    uint8_t nal_type;       /* of the first slice segment */
    uint8_t n_before, n_after, n_foll, n_lt_curr, n_lt_foll;
    int32_t before[16], after[16], foll[16];        /* picture order counts */
    int32_t lt_curr[16], lt_foll[16];               /* full count when the msb flag is set, else the lsb */
    uint8_t lt_curr_msb[16], lt_foll_msb[16];
};
struct n48_hevc;
struct n48_hevc *n48_hevc_new(void);
void n48_hevc_free(struct n48_hevc *);
/* 1: *config (session parameters this picture needs) and *request (version, fence, picture; the caller adds handle,
 * buffers, output layout and bitstream size) are filled; then n48_hevc_commit after a successful decode or
 * n48_hevc_cancel. 0: outside what the service decodes. *missing = references of the current picture that are not in
 * the picture buffer (the picture is still submitted; it can only be wrong where it uses them). */
int n48_hevc_prepare(struct n48_hevc *, const struct n48_hevc_in *, struct n48v_create *config,
                     struct n48v_decode *request, unsigned *missing);
void n48_hevc_commit(struct n48_hevc *);
void n48_hevc_cancel(struct n48_hevc *);
/* A new session (other size / buffering) starts with an empty picture buffer. */
void n48_hevc_reset(struct n48_hevc *);
