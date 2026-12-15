#include "bridge.h"
#include <stdint.h>
#include <string.h>
#include <immintrin.h>
#include <dispatch/dispatch.h>
#include <unistd.h>

/* Reviewer (16 Nov, card run x-h2160: 690 ms per 4K picture): the decoded picture is read from a
 * write-combined VRAM mapping, where ordinary loads are very slow. Streaming loads (MOVNTDQA) read a
 * whole 64-byte line through the fill buffers. Used only when the source line is 64-byte aligned and
 * lies inside the source mapping; everything else stays memcpy. */
__attribute__((target("sse4.1")))
static void row_stream(uint8_t *dst, const uint8_t *src, size_t n, const uint8_t *src_end) {
    size_t i = 0;
    for (; i + 64 <= n; i += 64) {
        __m128i a = _mm_stream_load_si128((__m128i *)(uintptr_t)(src + i));
        __m128i b = _mm_stream_load_si128((__m128i *)(uintptr_t)(src + i + 16));
        __m128i c = _mm_stream_load_si128((__m128i *)(uintptr_t)(src + i + 32));
        __m128i d = _mm_stream_load_si128((__m128i *)(uintptr_t)(src + i + 48));
        _mm_storeu_si128((__m128i *)(dst + i), a);
        _mm_storeu_si128((__m128i *)(dst + i + 16), b);
        _mm_storeu_si128((__m128i *)(dst + i + 32), c);
        _mm_storeu_si128((__m128i *)(dst + i + 48), d);
    }
    if (i < n) {
        if ((size_t)(src_end - (src + i)) >= 64) {
            uint8_t line[64] __attribute__((aligned(16)));
            for (unsigned k = 0; k < 64; k += 16)
                _mm_store_si128((__m128i *)(line + k), _mm_stream_load_si128((__m128i *)(uintptr_t)(src + i + k)));
            memcpy(dst + i, line, n - i);
        } else memcpy(dst + i, src + i, n - i);
    }
}
/* 0.4.7 (card, 16 Nov: n48_nv12_copy = 146 of 2617 samples of the decoder service, 5.6 % of a core for a 1440p60 video): the
 * destination is the caller's IOSurface, which the CPU does not read again (WindowServer's GPU samples it), and every picture
 * is new memory: ordinary stores first READ each destination line into the cache and later push another line out of it. When
 * source and destination lines are both 64-byte aligned the 64-byte blocks are written with non-temporal stores (MOVNTDQ);
 * the caller fences once after the whole picture. The loads stay streaming loads (free on ordinary memory, needed on a
 * write-combined mapping). */
__attribute__((target("sse4.1")))
static void row_stream_nt(uint8_t *dst, const uint8_t *src, size_t n, const uint8_t *src_end) {
    size_t i = 0;
    for (; i + 64 <= n; i += 64) {
        __m128i a = _mm_stream_load_si128((__m128i *)(uintptr_t)(src + i));
        __m128i b = _mm_stream_load_si128((__m128i *)(uintptr_t)(src + i + 16));
        __m128i c = _mm_stream_load_si128((__m128i *)(uintptr_t)(src + i + 32));
        __m128i d = _mm_stream_load_si128((__m128i *)(uintptr_t)(src + i + 48));
        _mm_stream_si128((__m128i *)(dst + i), a);
        _mm_stream_si128((__m128i *)(dst + i + 16), b);
        _mm_stream_si128((__m128i *)(dst + i + 32), c);
        _mm_stream_si128((__m128i *)(dst + i + 48), d);
    }
    if (i < n) row_stream(dst + i, src + i, n - i, src_end);   /* the tail (under 64 bytes): the old path */
}
static void row_copy(uint8_t *dst, const uint8_t *src, size_t n, const uint8_t *src_end, int stream, int nt) {
    if (stream && !((uintptr_t)src & 63)) {
        if (nt && !((uintptr_t)dst & 63)) row_stream_nt(dst, src, n, src_end);
        else row_stream(dst, src, n, src_end);
    } else memcpy(dst, src, n);
}

static int plane_end(size_t offset, size_t pitch, uint32_t rows,
                     uint32_t width, size_t cap, size_t *end) {
    if (!rows || pitch < width || offset > cap) return 0;
    size_t extent;
    if (__builtin_mul_overflow(pitch, (size_t)rows - 1, &extent) ||
        __builtin_add_overflow(extent, (size_t)width, &extent) ||
        extent > cap - offset) return 0;
    *end = offset + extent;
    return 1;
}

int n48_nv12_valid(const struct n48_nv12_view *v) {
    if (!v || !v->base || !v->bytes ||
        v->bytes > UINTPTR_MAX - (uintptr_t)v->base ||
        v->width < 16 || v->width > 16384 /* bytes per row: 8192 samples of P010 (HEVC 8K, kernel 0.1.170) */ || v->height < 16 || v->height > 4352 ||
        ((v->width | v->height) & 1)) return 0;
    size_t yend, uvend;
    return plane_end(v->y_offset, v->y_pitch, v->height, v->width, v->bytes, &yend) &&
           plane_end(v->uv_offset, v->uv_pitch, v->height / 2, v->width, v->bytes, &uvend) &&
           (yend <= v->uv_offset || uvend <= v->y_offset);
}

int n48_nv12_copy(const struct n48_nv12_view *dst, const struct n48_nv12_view *src) {
    if (!n48_nv12_valid(dst) || !n48_nv12_valid(src) ||
        dst->width != src->width || dst->height != src->height) return 0;
    uintptr_t d = (uintptr_t)dst->base, s = (uintptr_t)src->base;
    /* BO output and caller surface must not alias. Validate everything before
     * the first write; an error leaves the destination unchanged. */
    if (d < s + src->bytes && s < d + dst->bytes) return 0;
    const int stream = __builtin_cpu_supports("sse4.1");
    /* 0.4.7: non-temporal stores only for pictures of a megabyte and more (measured: 1080p .. 2160p take 52 - 58 % of the time,
     * 720p 72 %, but a 480p picture, which stays in the cache, takes 2.5 times as long). */
    const int nt = stream && (size_t)dst->width * dst->height * 3u / 2u >= ((size_t)1 << 20);
    const uint8_t *src_end = src->base + src->bytes;
    if (stream) _mm_mfence();
    /* 0.5.6 (22 Nov 2026, Premiere export of a 4K60 clip: the decoder thread is busy 93 %, 0.85 ms of each 6.25 ms picture is this copy):
     * a picture of 6 MB and more is copied as N48_COPY_PARTS bands of rows in parallel (the Y rows, then the UV rows, split evenly).
     * Each band ends with its own store fence. /private/tmp/n48va-copy1 keeps the single-threaded copy. */
    const uint32_t rows = dst->height + dst->height / 2;
    static dispatch_once_t copy1_once;
    static int single;
    dispatch_once(&copy1_once, ^{ single = access("/private/tmp/n48va-copy1", F_OK) == 0; });
    const size_t parts = (!single && (size_t)dst->width * dst->height * 3u / 2u >= ((size_t)6 << 20)) ? N48_COPY_PARTS : 1;
    const struct n48_nv12_view *dv = dst, *sv = src;
    void (^band)(size_t) = ^(size_t k) {
        const uint32_t r0 = (uint32_t)((uint64_t)rows * k / parts), r1 = (uint32_t)((uint64_t)rows * (k + 1) / parts);
        for (uint32_t r = r0; r < r1; ++r) {
            const unsigned plane = r >= dv->height;
            const uint32_t y = plane ? r - dv->height : r;
            const size_t dp = plane ? dv->uv_pitch : dv->y_pitch, sp = plane ? sv->uv_pitch : sv->y_pitch;
            row_copy(dv->base + (plane ? dv->uv_offset : dv->y_offset) + y * dp, sv->base + (plane ? sv->uv_offset : sv->y_offset) + y * sp,
                     dv->width, src_end, stream, nt);
        }
        if (stream) _mm_sfence();   /* 0.4.7: the non-temporal stores are complete before the picture is handed on */
    };
    if (parts > 1) dispatch_apply(parts, dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), band);
    else band(0);
    return 1;
}

void n48_nv12_clear_neutral(const struct n48_nv12_view *v, uint32_t pixel_format) {
    if (!v || !v->base || !n48_nv12_valid(v)) return;
    const int p010 = pixel_format == N48_PIXFMT_X420 || pixel_format == N48_PIXFMT_XF20;
    const int full = pixel_format == N48_PIXFMT_420F || pixel_format == N48_PIXFMT_XF20;
    if (p010) {
        /* P010 ('x420'/'xf20') stores 10-bit samples in the upper bits of little-endian uint16_t words (val << 6):
         * video-range black Y = 64<<6 (0x1000), full-range black Y = 0 (0x0000), neutral UV = 512<<6 (0x8000). */
        const uint8_t y_hi = full ? 0x00u : 0x10u;
        const uint32_t even_bytes = v->width & ~1u;
        for (uint32_t y = 0; y < v->height; y++) {
            uint8_t *row = v->base + v->y_offset + (size_t)y * v->y_pitch;
            if (full) {
                memset(row, 0, even_bytes);
            } else {
                for (uint32_t x = 0; x < even_bytes; x += 2u) { row[x] = 0x00u; row[x + 1u] = y_hi; }
            }
        }
        for (uint32_t y = 0; y < v->height / 2u; y++) {
            uint8_t *row = v->base + v->uv_offset + (size_t)y * v->uv_pitch;
            for (uint32_t x = 0; x < even_bytes; x += 2u) { row[x] = 0x00u; row[x + 1u] = 0x80u; }
        }
        return;
    }
    const uint8_t y_val = full ? 0u : 16u;
    for (uint32_t y = 0; y < v->height; y++)
        memset(v->base + v->y_offset + (size_t)y * v->y_pitch, y_val, v->width);
    for (uint32_t y = 0; y < v->height / 2u; y++)
        memset(v->base + v->uv_offset + (size_t)y * v->uv_pitch, 128u, v->width);
}
