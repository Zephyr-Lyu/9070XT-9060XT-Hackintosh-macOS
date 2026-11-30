/* SPDX-License-Identifier: MIT
 * Navi48 hardware encoder, user side: one kernel encode session (N48N selectors 40 / 42 / 43 / 44 on Navi48Accelerator). */
#pragma once
#include "n48enc_bits.h"

struct n48e_rate {
    uint32_t mode;                 /* 0 constant QP, 1 constant bit rate, 2 peak-constrained variable */
    uint32_t bitrate, peak, vbv;   /* bits per second, bits */
    uint32_t qp_i, qp_p, min_qp, max_qp;
    uint32_t preset;               /* 0 speed, 1 balance, 2 quality */
};
struct n48e_session {
    uint32_t connection, handle;
    struct n48e_stream stream;
    uint8_t *view;                 /* the kernel session's buffer mapped into this process */
    uint32_t pitch, chroma, output_at;   /* input picture layout (bytes) and where frames appear */
    uint32_t index, keys;          /* picture index in the current sequence, sequences started */
    uint64_t fence;
    int rate_pending;
    uint32_t last_reason, last_flags, last_wait_us;
    uint64_t last_kernel_us;
};
enum { N48E_OK = 0, N48E_NO_SERVICE = -1, N48E_NO_ENCODER = -2, N48E_REFUSED = -3, N48E_FAILED = -4 };

/* Connects (accelerator route, Hello, service status). Returns N48E_OK, N48E_NO_SERVICE or N48E_NO_ENCODER (older kernel). */
int n48e_connect(struct n48e_session *);
/* Creates the kernel session for `stream` (defaults already filled). */
int n48e_open(struct n48e_session *, const struct n48e_stream *);
/* Encodes the picture the caller has written to the view. *data / *bytes = the slice NAL units (Annex B), valid until the
 * next call. `key` forces a new sequence; *was_key says what was coded. */
int n48e_encode(struct n48e_session *, int key, const struct n48e_rate *, const uint8_t **data, size_t *bytes, int *was_key);
/* The same with a slice header template the caller made (header / inst / misc / deblock of `tmpl`; see n48e_hevc_ext). */
int n48e_encode_ext(struct n48e_session *, int key, const struct n48e_rate *, const struct n48v_encode *tmpl, const uint8_t **data, size_t *bytes);
void n48e_close(struct n48e_session *);
static inline uint8_t *n48e_luma(const struct n48e_session *s) { return s->view; }
static inline uint8_t *n48e_chroma(const struct n48e_session *s) { return s->view + s->chroma; }
