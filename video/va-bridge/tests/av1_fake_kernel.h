/* A fake Navi48 kernel VCN service for host tests (struct n48_io): the kernel's AV1 rules (vcn_service_abi.h contract and the
 * extra refusals in KERNEL-STATUS.md) and VP9 rules (vcn_service_pure.h createValid / vp9Valid, REVIEW 939 / 0.0.998), slot ->
 * fence bookkeeping, a picture whose luma bytes are the fence and chroma bytes the slot. Several sessions may be open (a
 * VideoToolbox decoder replaced by a new one); DECODE goes to the newest. No IOKit, no GPU. */
#pragma once
#include "bridge.h"
struct fake {
    uint32_t status_flags;      /* STATUS / CREATE reply capability flags */
    int create_refuse;          /* CREATE answers a reason (Resources) */
    int no_view;                /* CREATE reply without the writable view */
    int fail_decode_at;
    int surface;                /* offer surface output (N48V_FLAG_SURFACE / _ANY / _CACHE) and write the caller's surface */
    unsigned surfaced;          /* decodes written straight into the caller's surface */         /* DECODE number that fails (0 = none) */
    unsigned creates, destroys, decodes, bo_live;
    uint32_t session, w, h, profile, codec;  /* the newest session (0 = none) */
    uint32_t handles;           /* handles given out */
    uint8_t *views[64];         /* the view of every open session, by handle */
    uint32_t last_slot;         /* slot of the last DECODE */
    unsigned vp9_decodes, sizes_seen; uint32_t max_w, max_h;
    uint8_t *view; size_t view_bytes, in_off;
    uint32_t pitch, chroma, out_bytes;
    uint64_t slot_fence[9], last_fence;
    int slot_used[9];
    /* last DECODE, for the test */
    struct n48v_av1 pic;
    rvcn_dec_message_av1_t msg;
    uint8_t segfg[N48V_AV1_FG_BYTES];
    uint32_t bitstream_bytes;
    char why[200];
    uint8_t *bo[64]; size_t bo_bytes[64];
};
struct fake *fake_new(void);
void fake_free(struct fake *);
struct n48_io fake_io(struct fake *);
