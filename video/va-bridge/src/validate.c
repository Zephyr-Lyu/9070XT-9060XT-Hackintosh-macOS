#include "h264_stream.h"

/* Values transcribed from ref/kernel/vcn_service_pure.h:createValid.
 * This is a caller preflight, not an ABI extension or replacement kernel gate. */
int n48_create_valid(const struct n48v_create *c) {
    /* Kernel 0.0.939: VP9 profile 0. */
    if (c && c->codec == N48V_CODEC_VP9)
        return c->version == 1 && !c->reserved && c->width >= 16 && c->width <= 4096 && c->height >= 16 &&
            c->height <= 2304 && !((c->width | c->height) & 1) && (c->profile == 0 || c->profile == 2 /* 10-bit: kernel 0.0.998 */) && !c->level && c->max_dpb == N48V_VP9_SLOTS;
    /* Kernel 0.1.91: AV1 Main, 8-bit (profile 0) or 10-bit (profile 2), fixed size. */
    if (c && c->codec == N48V_CODEC_AV1)
        return c->version == 1 && !c->reserved && c->width >= 16 && c->width <= 4096 && c->height >= 16 &&
            c->height <= 2304 && !((c->width | c->height) & 1) && (c->profile == 0 || c->profile == 2) && !c->level &&
            c->max_dpb == N48V_AV1_SLOTS;
    /* Kernel 0.0.941: HEVC Main. Kernel 0.1.170: up to 8192x4352 (an older kernel refuses the CREATE: software decode). */
    if (c && c->codec == N48V_CODEC_HEVC)
        return c->version == 1 && !c->reserved && c->width >= 16 && c->width <= 8192 && c->height >= 16 &&
            c->height <= 4352 && !((c->width | c->height) & 1) && (c->profile == 1 || c->profile == 2 /* Main10: kernel 0.0.942 */) &&
            !c->level && c->max_dpb >= 2 && c->max_dpb <= 17;
    if (!c || c->version != 1 || c->codec != N48V_CODEC_H264 || c->reserved ||
        c->width < 16 || c->width > 4096 || c->height < 16 || c->height > 2304 ||
        ((c->width | c->height) & 1) || !c->max_dpb || c->max_dpb > 17 ||
        (c->profile != 66 && c->profile != 77 && c->profile != 100)) return 0;
    switch (c->level) {
    case 10: case 11: case 12: case 13: case 20: case 21: case 22:
    case 30: case 31: case 32: case 40: case 41: case 42:
    case 50: case 51: case 52: case 60: case 61: case 62: return 1;
    default: return 0;
    }
}

/* Wire CREATE request validator: stream config fields keep n48_create_valid's bounds while reserved accepts
 * known negotiation flags (N48V_CREATE_KNOWN_FLAGS) and rejects any unknown bit. */
int n48_create_req_valid(const struct n48v_create *c) {
    if (!c || (c->reserved & ~(uint32_t)N48V_CREATE_KNOWN_FLAGS)) return 0;
    struct n48v_create clean = *c;
    clean.reserved = 0;
    return n48_create_valid(&clean);
}
