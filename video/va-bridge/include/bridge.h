#pragma once
#include "h264_stream.h"
#include "vp9_stream.h"
#include "hevc_stream.h"
#include "av1_stream.h"

/* SDK-neutral transport. A host test cannot reach IOKit: it links fake_io.c,
 * never native_iokit.c. These are internal interfaces, not AVD structures. */
struct n48_io {
    void *opaque;
    int (*open)(void *, uint32_t *connection);
    int (*close)(void *, uint32_t connection);
    int (*call)(void *, uint32_t, uint32_t selector,
                const uint64_t *, uint32_t, const void *, size_t,
                uint64_t *, uint32_t *, void *, size_t *);
    int (*map)(void *, uint32_t, uint32_t bo, uint8_t **, size_t *);
    int (*unmap)(void *, uint32_t, uint32_t bo, uint8_t *);
    void (*log)(void *, const char *stage, int status, uint32_t reason);
    /* Diagnostic registry state is shared/advisory, never submission evidence. */
    void (*diagnostic)(void *, uint32_t connection, uint32_t selector);
    int (*wait_ms)(void *, unsigned milliseconds);
    int (*wait_us)(void *, unsigned microseconds);   /* 0.4.6, optional: a finer wait for the first retries (else wait_ms) */
};

/* Existing SDK kIOReturnBusy; this is not a kernel ABI extension. */
#define N48_NATIVE_BUSY UINT32_C(0xe00002d5)
/* 0.4.4 (17 Nov 2026): the kernel decoder service runs ONE call at a time and answers Busy to every other caller meanwhile. With a
 * second player (Edge decoding 4K while VLC opens a film) a caller meets Busy for the length of the other's picture (6..8 ms for 4K,
 * up to ~1.3 s for the first picture of a session). Five attempts 2 ms apart gave up within 8 ms, and STATUS was not retried at all:
 * VLC's decoder asked for the status once, was told Busy and fell back to software. Now every service call is retried, 1 ms apart,
 * for up to 2 s. */
#define N48_BUSY_ATTEMPTS 2000u
#define N48_BUSY_DELAY_MS 1u
/* 0.4.6 (17 Nov 2026, VLC + Edge playing together: 11,000 Busy answers in two minutes): a Busy that is retried is NORMAL when two
 * players share the service. It is no longer logged or diagnosed (each one cost an error log line and a registry read in the
 * waiting decoder), and the first N48_BUSY_FAST retries wait N48_BUSY_FAST_US instead of a whole millisecond. Only a call that
 * finally fails is reported. */
/* 0.5.6: 50 us steps (were 200 us x 40): during an export the decoder meets the encoder's job at nearly every picture and slept
 * 200 us each time; the fast window stays 8 ms. */
#define N48_BUSY_FAST 160u
#define N48_BUSY_FAST_US 50u
#define N48_COPY_PARTS 3u   /* 0.5.6: bands of a big picture copied in parallel (nv12.c) */

/* Both planes live in ONE caller-owned mapping. Offsets may include a gap;
 * row pitches may differ. Only active width bytes in each row are written. */
struct n48_nv12_view {
    uint8_t *base;
    size_t bytes, y_offset, uv_offset, y_pitch, uv_pitch;
    uint32_t width, height;
};
#define N48_PIXFMT_420V UINT32_C(0x34323076) /* '420v': 8-bit NV12 video range */
#define N48_PIXFMT_420F UINT32_C(0x34323066) /* '420f': 8-bit NV12 full range */
#define N48_PIXFMT_X420 UINT32_C(0x78343230) /* 'x420': 10-bit P010 video range */
#define N48_PIXFMT_XF20 UINT32_C(0x78663230) /* 'xf20': 10-bit P010 full range */
int n48_nv12_valid(const struct n48_nv12_view *);
int n48_nv12_copy(const struct n48_nv12_view *dst,
                  const struct n48_nv12_view *src);
void n48_nv12_clear_neutral(const struct n48_nv12_view *dst, uint32_t pixel_format);

enum n48_result {
    N48_OK = 0, N48_ERROR = -1, N48_ARGUMENT = -2, N48_BUSY = -3,
    N48_UNSUPPORTED = -4, N48_DEAD = -5, N48_RESOURCES = -6
};
struct n48_completion { uint64_t fence, cookie; int32_t poc; };
struct n48_bridge;
struct n48_bridge *n48_bridge_new(const struct n48_io *);
/* Synchronous. CREATE/DECODE retry only definite native Busy (nothing submitted),
 * at most five attempts with four 2 ms delays. Other errors never retry.
 * Success means confirmed fence + copied pixels. cookie belongs to the caller. */
int n48_bridge_decode(struct n48_bridge *, const uint8_t *, size_t,
                      const struct n48_nv12_view *, uint64_t cookie,
                      struct n48_completion *);
/* VP9 (kernel 0.0.939+): ONE frame (split superframes with n48_vp9_split). A decoded frame is written to dst (hidden
 * frames too: the caller decides what to show). show_existing_frame decodes nothing: the result names the stored
 * picture (slot + fence of an earlier result) and dst is left alone. A key frame of another size replaces the session. */
struct n48_vp9_result { uint64_t fence; uint32_t slot, width, height; uint8_t decoded, show, show_existing, key; };
int n48_bridge_decode_vp9(struct n48_bridge *, const uint8_t *frame, size_t bytes,
                          const struct n48_nv12_view *dst, struct n48_vp9_result *);
/* HEVC Main (kernel 0.0.941+). `in` = what the parameter sets and the slice header say (include/hevc_stream.h), au =
 * the picture's slice segment NAL units (Annex B), lists = 992 bytes of scaling lists (Mesa rvcn_dec_hevc_its_t) or NULL.
 * The kernel session is created at the first picture (its buffering comes from the SPS); another size / buffering at an
 * IRAP picture replaces it. */
struct n48_hevc_result { uint64_t fence; uint32_t slot, missing; int32_t poc; };
int n48_bridge_decode_hevc(struct n48_bridge *, const struct n48_hevc_in *in, const uint8_t *au, size_t bytes,
                           const uint8_t *lists, const struct n48_nv12_view *dst, struct n48_hevc_result *);
/* AV1 (kernel 0.1.91+, N48V_CODEC_AV1). The session is made at decoder creation (n48_bridge_start_av1: codec 4, profile 0 / 2
 * for 8 / 10-bit, fixed size); a kernel without N48V_FLAG_AV1, or a session without the writable view, is N48_UNSUPPORTED and
 * leaves nothing behind (VideoToolbox then takes its software decoder). Per temporal unit: n48_bridge_av1_next until N48_AV1_END;
 * N48_AV1_DECODE -> n48_bridge_decode_av1 (tile data into the view's input area, the message and seg/fg buffer into the AV1 side
 * area, one DECODE; the picture into dst: the caller's surface when the kernel can write it, else copied from the view; the
 * stream state advances only when the decode succeeded); N48_AV1_SHOW -> nothing is decoded: show the picture stored for
 * info.slot (a shown key frame has already refreshed the reference names). A frame of another size or bit depth than the
 * session is N48_AV1_UNSUPPORTED. */
struct n48_av1_result { uint64_t fence; uint32_t slot, width, height; uint8_t decoded, show, key, grain; };
int n48_bridge_start_av1(struct n48_bridge *, uint32_t width, uint32_t height, int ten);
int n48_bridge_av1_config(struct n48_bridge *, const uint8_t *av1c, size_t bytes); /* N48_AV1_END / BAD / UNSUPPORTED */
int n48_bridge_av1_next(struct n48_bridge *, const uint8_t *tu, size_t bytes, size_t *pos, struct n48_av1_info *info);
int n48_bridge_decode_av1(struct n48_bridge *, const struct n48_nv12_view *dst, struct n48_av1_result *);
/* the stream parser of this bridge (sequence info, sign-bias switch); NULL before the first AV1 call */
struct n48_av1 *n48_bridge_av1(struct n48_bridge *);
/* the VP9 stream state of this bridge (reference map: n48_vp9_named_slots); made on first use */
struct n48_vp9 *n48_bridge_vp9(struct n48_bridge *);
/* After n48_bridge_connect: reply flags of the service (N48V_FLAG_HEVC = the kernel decodes HEVC). */
uint32_t n48_bridge_service_flags(const struct n48_bridge *);
/* Creates the VP9 kernel session NOW (decoder creation time): a kernel without VP9, a size outside the service or no
 * session left then fail the creation instead of the first picture. */
int n48_bridge_start_vp9(struct n48_bridge *, uint32_t width, uint32_t height, int ten /* 0.5.7: profile 2 (a 10-bit output format) */);
/* Probe lease contract (0.5.14+):
 * H.264 and HEVC sessions are normally opened at frame 1 (once SPS/PPS buffering is known), where a resource
 * refusal can no longer fall back to software decode in AppleGVA (AppleGVA ignores it and hands out unwritten
 * pictures). n48_bridge_probe() creates a matching kernel session during decoder creation so a resource shortage
 * fails creation cleanly (letting VideoToolbox choose software decode), and parks that session in
 * N48_LEASE_PARKED so frame 1 reuses it in place without a destroy/recreate VRAM race window.
 *
 * Lease bounds, active expiration, and repeat-probe policy:
 * - Default TTL: N48_PROBE_LEASE_TTL_NS (2 s) measured from probe creation (probe_origin_ns).
 * - Hard maximum residency cap: N48_PROBE_LEASE_MAX_NS (2 s). Any configured TTL above N48_PROBE_LEASE_MAX_NS
 *   is clamped to N48_PROBE_LEASE_MAX_NS; ttl_ns == 0 requests immediate creation-then-release (no parked lease).
 * - Active expiration: a lifecycle-managed monotonic background timer wakes at the earliest parked deadline
 *   (0% CPU when idle; scheduling tolerance <= N48_PROBE_LEASE_TOLERANCE_NS = 100 ms under normal scheduling)
 *   and tears down expired parked sessions and their BOs exact-once even if the bridge receives zero further calls.
 * - Repeat probes: repeated n48_bridge_probe() calls for the same unexpired config reuse the parked lease and
 *   NEVER extend probe_deadline_ns beyond probe_origin_ns + min(ttl_ns, N48_PROBE_LEASE_MAX_NS). A probe for a
 *   different config or after expiry destroys the old parked session first and opens a fresh bounded lease.
 * - Promotion & teardown: frame 1 / start_vp9 / start_av1 with a matching unexpired config promotes the lease to
 *   N48_LEASE_ACTIVE_PLAYBACK (immune to timer reaping). A mismatched config or expired lease is destroyed and
 *   replaced cleanly. n48_bridge_free() drains any in-flight reaper before freeing the bridge.
 * - Return value: N48_OK = matching session created (parked for <= min(ttl_ns, 2 s), or released immediately if
 *   ttl_ns == 0); N48_RESOURCES / error = refuse the decoder. */
#define N48_PROBE_LEASE_TTL_NS       UINT64_C(2000000000) /* 2 s default bounded probe -> frame 1 lease TTL */
#define N48_PROBE_LEASE_MAX_NS       UINT64_C(2000000000) /* 2 s hard maximum residency cap (never extended) */
#define N48_PROBE_LEASE_TOLERANCE_NS UINT64_C(100000000)  /* 100 ms active timer scheduling tolerance */
enum n48_lease_state {
    N48_LEASE_NONE = 0,
    N48_LEASE_PARKED = 1,
    N48_LEASE_ACTIVE_PLAYBACK = 2,
    N48_LEASE_REAPING = 3,
    N48_LEASE_CLOSED = 4
};
int n48_bridge_probe(struct n48_bridge *, const struct n48v_create *config);
uint32_t n48_bridge_out_mask(const struct n48_bridge *);
uint32_t n48_bridge_last_reason(const struct n48_bridge *);
int n48_bridge_has_probe_lease(const struct n48_bridge *);
enum n48_lease_state n48_bridge_lease_state(const struct n48_bridge *);
unsigned n48_bridge_poll_expired_leases(void);
void n48_bridge_set_probe_clock(struct n48_bridge *, uint64_t (*clock_ns)(void *), void *opaque, uint64_t ttl_ns);
void n48_bridge_invalidate_view(struct n48_bridge *);
/* Caller must exclude destruction from all other calls, as with free(). */
int n48_bridge_free(struct n48_bridge *);
struct n48_h264 *n48_bridge_parser(struct n48_bridge *);
int n48_bridge_connect(struct n48_bridge *);
void n48_bridge_timing(const struct n48_bridge *, uint64_t *call_ns, uint64_t *copy_ns, uint64_t *kernel_us);
uint64_t n48_bridge_wait_us(const struct n48_bridge *);
const char *n48_reason_name(uint32_t);
