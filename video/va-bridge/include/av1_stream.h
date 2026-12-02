/* SPDX-License-Identifier: MIT
 * AV1 stream state for the Navi48 kernel VCN service (kernel 0.1.91+, N48V_CODEC_AV1): parses the low-overhead OBU format
 * (temporal units as in MP4 / WebM / IVF samples, sequence headers also from the av1C record), keeps everything AV1 carries
 * from frame to frame (reference names -> session slot + fence, order hints, loop-filter deltas, segmentation features,
 * global motion and film grain parameters through primary_ref_frame / load_grain_params) and builds, per frame, what the
 * kernel takes: struct n48v_av1, Mesa's rvcn_dec_message_av1_t (VCN 5.0, av1 VER_2), Mesa's rvcn_dec_av1_segment_fg_t and the
 * frame's tile data (tile payloads concatenated, tile_size fields removed). The firmware parses the tiles and keeps the CDFs
 * and motion vectors of every reference slot.
 *
 * The OBU / header parser is a port of ref-vcn (github.com/wh0ami7/vcn-video-decoders) vcnav1/av1parse.c:
 *   Copyright (c) 2026 DrogaBox (https://github.com/DrogaBox) and Izzy (https://github.com/wh0ami7), MIT License (LICENSES/vcn-video-decoders-MIT-LICENSE.txt).
 */
#pragma once
#include "vcn_service_abi.h"
#include "av1_wire.h"
#include "av1_header.h"
#include <stddef.h>
#include <stdint.h>

/* n48_av1_next results */
enum {
    N48_AV1_BAD = 0,         /* corrupt / not conforming: nothing changed */
    N48_AV1_DECODE = 1,      /* a frame to decode: request / message / seg+fg / tiles are ready; then commit or cancel */
    N48_AV1_SHOW = 2,        /* show_existing_frame: nothing to decode, info names the stored picture; state already advanced */
    N48_AV1_END = 3,         /* the temporal unit has no further frame */
    N48_AV1_UNSUPPORTED = 4, /* valid AV1 the service does not decode (superres, scaling, intrabc, 4:4:4, mono, 12-bit, ...) */
    N48_AV1_MISSING = 5,     /* a reference (or the frame to show) was never decoded in this stream */
};

struct n48_av1_info {
    uint32_t width, height;               /* frame size (UpscaledWidth x FrameHeight) */
    uint32_t render_width, render_height;
    uint32_t slot;                        /* session slot written (DECODE) / holding the picture to show (SHOW) */
    uint64_t fence;                       /* fence of that decode */
    uint32_t bit_depth, order_hint, tiles, tile_bytes;
    uint8_t frame_type, show_frame, showable_frame, show_existing, key, apply_grain, refresh, error_resilient;
    const char *why;                      /* BAD / UNSUPPORTED / MISSING: a short reason */
};

struct n48_av1;
struct n48_av1 *n48_av1_new(void);
void n48_av1_free(struct n48_av1 *);
/* av1C configuration record (ISO-BMFF / Matroska CodecPrivate): 4 bytes, then configOBUs (a sequence header and metadata
 * only). Returns N48_AV1_END on success (the sequence header, if any, is in force), BAD or UNSUPPORTED. */
int n48_av1_config(struct n48_av1 *, const uint8_t *av1c, size_t bytes);
/* The next frame of a temporal unit: parses OBUs from data + *pos and stops after the OBU that completes a frame (*pos is
 * moved past it). DECODE: the frame's request (n48_av1_request, fence = previous fence + 1), message, seg/fg buffer and tile
 * data are ready; call n48_av1_commit once the decode succeeded, n48_av1_cancel if not (the state then stays as it was).
 * SHOW: show_existing_frame (committed already: a shown key frame refreshes every reference name). END: nothing left in the
 * temporal unit. BAD / UNSUPPORTED / MISSING: the state is unchanged; stop this temporal unit. */
int n48_av1_next(struct n48_av1 *, const uint8_t *data, size_t bytes, size_t *pos, struct n48_av1_info *info);
void n48_av1_commit(struct n48_av1 *);
void n48_av1_cancel(struct n48_av1 *);
/* After DECODE: what goes to the kernel. The request has version, fence and the AV1 picture (struct n48v_av1 at pic);
 * the caller adds handle, buffers, bitstream size / offset and output layout. */
const struct n48v_decode *n48_av1_request(const struct n48_av1 *);
const rvcn_dec_message_av1_t *n48_av1_message(const struct n48_av1 *);
const rvcn_dec_av1_segment_fg_t *n48_av1_segfg(const struct n48_av1 *);
const uint8_t *n48_av1_tiles(const struct n48_av1 *, size_t *bytes);
const struct n48_av1_hdr *n48_av1_header(const struct n48_av1 *);
void n48_av1_sequence(const struct n48_av1 *, struct n48_av1_seq_info *);
/* The session's output bit depth decides p010_mode / msb_mode: 10-bit streams are always decoded to P010. */
/* ref_frame_sign_bias in the message: 0 (radeonsi's VA path leaves it 0; default) or 1 = the spec's RefFrameSignBias. */
void n48_av1_set_sign_bias(struct n48_av1 *, int spec_values);
/* Session slots a reference name holds in the committed state (bit i = slot i): only these can be shown again
 * (show_existing_frame), so a caller may let go of what it keeps for the other slots. */
uint32_t n48_av1_named_slots(const struct n48_av1 *);
