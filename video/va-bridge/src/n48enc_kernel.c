/* SPDX-License-Identifier: MIT
 * Navi48 hardware encoder, user side: the kernel encode session. */
#include "n48enc_kernel.h"
#include <IOKit/IOKitLib.h>
#include <mach/mach.h>
#include <string.h>
#include <time.h>

#define N48N_UC_TYPE 0x4E34384Eu
#define N48N_ABI_VERSION 1u
#define N48N_SEL_HELLO 0

/* The service runs one call at a time; a Busy answer means nothing was submitted. Retried for up to two seconds. */
static kern_return_t call(uint32_t connection, uint32_t selector, const uint64_t *scalar, uint32_t scalars,
                          const void *in, size_t bytes, struct n48v_reply *reply) {
    kern_return_t rc = kIOReturnError;
    for (unsigned attempt = 0; attempt < 2000; attempt++) {
        size_t out = sizeof *reply;
        memset(reply, 0, sizeof *reply);
        rc = IOConnectCallMethod(connection, selector, scalar, scalars, in, bytes, NULL, NULL, reply, &out);
        if (rc != kIOReturnBusy) return rc == kIOReturnSuccess && out != sizeof *reply ? kIOReturnError : rc;
        const struct timespec nap = {0, attempt < 40 ? 200000 : 1000000};
        nanosleep(&nap, NULL);
    }
    return rc;
}

int n48e_connect(struct n48e_session *s) {
    if (s->connection) return N48E_OK;
    io_service_t accel = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("Navi48Accelerator"));
    if (!accel) return N48E_NO_SERVICE;
    io_connect_t connection = 0;
    const kern_return_t rc = IOServiceOpen(accel, mach_task_self(), N48N_UC_TYPE, &connection);
    IOObjectRelease(accel);
    if (rc != kIOReturnSuccess || !connection) { s->last_reason = (uint32_t)rc; return N48E_NO_SERVICE; }
    const uint64_t hello[2] = {N48N_ABI_VERSION, 0};
    uint64_t answer[4] = {0};
    uint32_t count = 4;
    struct n48v_reply reply;
    const uint64_t global = 0;
    if (IOConnectCallMethod(connection, N48N_SEL_HELLO, hello, 2, NULL, 0, answer, &count, NULL, NULL) != kIOReturnSuccess ||
        count != 4 || answer[0] != N48N_ABI_VERSION ||
        call(connection, N48V_STATUS, &global, 1, NULL, 0, &reply) != kIOReturnSuccess || reply.version != N48V_VERSION) {
        IOServiceClose(connection);
        return N48E_NO_SERVICE;
    }
    s->last_flags = reply.flags;
    if (!(reply.flags & 1u) || (reply.flags & 4u)) { IOServiceClose(connection); return N48E_NO_SERVICE; }
    if (!(reply.flags & N48V_FLAG_ENCODER)) { IOServiceClose(connection); return N48E_NO_ENCODER; }
    s->connection = connection;
    return N48E_OK;
}

int n48e_open(struct n48e_session *s, const struct n48e_stream *stream) {
    const int rc = n48e_connect(s);
    if (rc) return rc;
    struct n48v_create c;
    struct n48v_reply reply;
    n48e_create(stream, &c);
    const kern_return_t kr = call(s->connection, N48V_CREATE, NULL, 0, &c, sizeof c, &reply);
    s->last_reason = kr == kIOReturnSuccess ? reply.reason : (uint32_t)kr;
    if (kr != kIOReturnSuccess) return kr == kIOReturnBadArgument ? N48E_REFUSED : N48E_FAILED;
    const uint64_t view = reply.reserved[0] | (uint64_t)reply.reserved[1] << 32;
    s->handle = reply.handle;
    if (!(reply.flags & N48V_FLAG_ENCODER) || !view || !reply.pitch || !reply.chroma_offset) { n48e_close(s); return N48E_FAILED; }
    s->stream = *stream;
    s->view = (uint8_t *)(uintptr_t)view;
    s->pitch = reply.pitch; s->chroma = reply.chroma_offset;
    s->output_at = (reply.flags & N48V_FLAG_BIG_VIEW) ? N48V_IN_OFFSET_BIG : N48V_IN_OFFSET;
    s->index = 0; s->fence = 0; s->rate_pending = 1;
    return N48E_OK;
}

static int encode_common(struct n48e_session *s, int key, const struct n48e_rate *rate, const struct n48v_encode *tmpl, const uint8_t **data, size_t *bytes, int *was_key);
int n48e_encode(struct n48e_session *s, int key, const struct n48e_rate *rate, const uint8_t **data, size_t *bytes, int *was_key) {
    return encode_common(s, key, rate, NULL, data, bytes, was_key);
}
int n48e_encode_ext(struct n48e_session *s, int key, const struct n48e_rate *rate, const struct n48v_encode *tmpl, const uint8_t **data, size_t *bytes) {
    return encode_common(s, key, rate, tmpl, data, bytes, NULL);
}
static int encode_common(struct n48e_session *s, int key, const struct n48e_rate *rate, const struct n48v_encode *tmpl, const uint8_t **data, size_t *bytes, int *was_key) {
    if (!s->connection || !s->handle || !s->view) return N48E_FAILED;
    if (key) s->index = 0;
    struct n48v_encode e;
    struct n48v_reply reply;
    memset(&e, 0, sizeof e);
    e.version = 1; e.handle = s->handle; e.fence = ++s->fence;
    e.flags = (s->index ? 0u : N48V_ENC_KEY) | ((s->rate_pending || !s->index) ? N48V_ENC_RATE : 0u);
    e.rc_mode = rate->mode;
    if (rate->mode) { e.bitrate = rate->bitrate; e.peak_bitrate = rate->peak; e.vbv_bits = rate->vbv; e.vbv_fill = 64; }
    e.fps_num = s->stream.fps_num ? s->stream.fps_num : 30; e.fps_den = s->stream.fps_den ? s->stream.fps_den : 1;
    e.qp_i = rate->qp_i; e.qp_p = rate->qp_p; e.min_qp = rate->min_qp; e.max_qp = rate->max_qp; e.preset = rate->preset;
    if (tmpl) {
        memcpy(e.header, tmpl->header, sizeof e.header); memcpy(e.inst, tmpl->inst, sizeof e.inst);
        memcpy(e.misc, tmpl->misc, sizeof e.misc); memcpy(e.deblock, tmpl->deblock, sizeof e.deblock); e.poc = tmpl->poc;
    } else n48e_picture(&s->stream, s->index, s->keys, &e);
    const kern_return_t kr = call(s->connection, N48V_ENCODE, NULL, 0, &e, sizeof e, &reply);
    s->last_reason = kr == kIOReturnSuccess ? reply.reason : (uint32_t)kr;
    if (kr != kIOReturnSuccess || !reply.output_bytes || reply.output_bytes > N48V_ENC_MAX_OUTPUT) {
        s->index = 0; s->rate_pending = 1;     /* the next picture starts a new sequence */
        return kr == kIOReturnBadArgument ? N48E_REFUSED : N48E_FAILED;
    }
    s->last_wait_us = reply.wait_us; s->last_kernel_us = reply.elapsed_us;
    if (was_key) *was_key = !s->index;
    if (!s->index) s->keys++;
    s->index++; s->rate_pending = 0;
    *data = s->view + s->output_at; *bytes = reply.output_bytes;
    return N48E_OK;
}

void n48e_close(struct n48e_session *s) {
    if (s->connection && s->handle) {
        struct n48v_reply reply;
        const uint64_t handle = s->handle;
        (void)call(s->connection, N48V_DESTROY, &handle, 1, NULL, 0, &reply);
    }
    if (s->connection) IOServiceClose(s->connection);
    s->connection = 0; s->handle = 0; s->view = NULL;
}
