/* SPDX-License-Identifier: MIT
 * VP9 profile 0 stream state for the Navi48 kernel VCN service (kernel 0.0.939+): parses the uncompressed frame
 * header, keeps what VP9 carries from frame to frame (reference map, loop-filter deltas, segmentation features) and
 * fills the kernel's picture request. The firmware parses the compressed header and the tiles.
 */
#pragma once
#include "vcn_service_abi.h"
#include <stddef.h>
#include <stdint.h>

struct n48_vp9;
struct n48_vp9_info {
    uint32_t width, height;         /* frame size (of the shown picture for show_existing) */
    uint32_t slot;                  /* session slot this frame is stored in / the slot to show */
    uint64_t fence;                 /* fence of the decode that writes / wrote that slot */
    uint32_t header_bytes, compressed_bytes;
    uint8_t profile, show_existing, show_frame, key, intra_only, error_res, refresh, reserved;
};
enum { N48_VP9_BAD = 0, N48_VP9_DECODE = 1, N48_VP9_SHOW = 2 };

struct n48_vp9 *n48_vp9_new(void);
void n48_vp9_free(struct n48_vp9 *);
/* ONE frame (not a superframe). N48_VP9_DECODE: *request holds version, fence, bitstream_bytes and the VP9 picture
 * (the caller adds handle, buffers and output layout), then n48_vp9_commit after a successful decode or
 * n48_vp9_cancel. N48_VP9_SHOW: show_existing_frame, nothing to decode, info names the stored picture.
 * N48_VP9_BAD: corrupt, or outside what the service decodes (profile, reference scaling, missing reference). */
int n48_vp9_prepare(struct n48_vp9 *, const uint8_t *frame, size_t bytes, struct n48_vp9_info *info,
                    struct n48v_decode *request);
void n48_vp9_commit(struct n48_vp9 *);
void n48_vp9_cancel(struct n48_vp9 *);
/* Superframe index: number of frames (1..8) with their offsets and sizes; a plain frame is one entry. 0 = corrupt. */
unsigned n48_vp9_split(const uint8_t *data, size_t bytes, uint32_t offset[8], uint32_t size[8]);
/* Session slots the reference map names now (bit i = slot i): pictures of other slots can never be shown again. */
uint32_t n48_vp9_named_slots(const struct n48_vp9 *);
/* What a frame's uncompressed header says before it is decoded (no state needed): the size of key and intra-only frames
 * (0 for inter frames: theirs comes from the references), the profile and bit depth, and whether the service can decode
 * such a frame at all (profiles 1 / 3, 12-bit and RGB: unsupported = 1). Returns 0 for a header that is not VP9. */
struct n48_vp9_peek {
    uint32_t width, height;
    uint8_t profile, ten, show_existing, existing_idx, key, intra_only, show_frame, unsupported, full_range;
};
int n48_vp9_peek(const uint8_t *frame, size_t bytes, struct n48_vp9_peek *out);
