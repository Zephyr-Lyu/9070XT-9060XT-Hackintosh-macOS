/*
 *  Navi48DisplayOps.h - the interface between the bring-up kext (owner of the GPU and of the monitor B's and the monitor A's display planes; ESP-injected: rebuilds are free) and the Navi48Framebuffer of the
 *  Navi48Accel aux kext (ANY rebuild of the aux kext needs the new-install-path procedure), an internal design note "M5 build spec: Navi48Framebuffer for the monitor B", section 3, and (0.0.658,
 *  ABI 2) "monitor A (instance 1) plane + framebuffer spec at 1080p60", corrections 5 and 6 and section 4.
 *  BYTE-IDENTICAL copies live in src/navi48-bringup/src/ and tools/native/navi48accel/src/ (both host tests compare them). Plain C, append-only, like Navi48MetalOps.h.
 *
 *  RULE: the aux framebuffer is THIN. It answers IOFramebuffer's questions from an IMMUTABLE SNAPSHOT (N48DispSnap) taken ONCE by the bring-up kext's `fbpublish 2` verb (after the
 *  plane was held: `disp2 fbhold 2`), and it touches no register. Every decision (is the snapshot sane, may the framebuffer start) is made by the functions at the end of this file,
 *  which both sides compile (so they cannot disagree).
 *
 *  Reached through the nub: nub->callPlatformFunction(N48_DISP_FN_SYMBOL, false, &ops (a const struct N48DispOps pointer), 0, 0, 0) returns kIOReturnSuccess and stores a pointer to a
 *  STATIC const table (valid while the bring-up kext is loaded).
 */
#ifndef NAVI48_DISPLAY_OPS_H
#define NAVI48_DISPLAY_OPS_H

#include <stdint.h>

#define N48_DISP_FN_SYMBOL    "n48.disp.ops"
#define N48_DISP_NUB_CLASS    "Navi48DisplayNub"
#define N48_DISP_INDEX_KEY    "Navi48DisplayIndex"      /* the nub's OSNumber property; the aux personalities match Navi48DisplayIndex = 1 (the monitor B) and = 2 (the monitor A, ABI 2) */
#define N48_DISP_ABI          3u                        /* 0.0.665: ABI 3 = ABI 2 + the appended set_mode / mode_state hooks (offsets 72 / 80) and N48_DISP_FLAG_MODESET; 0.0.658: ABI 2 = the per-index geometry table below */
#define N48_DISP_ABI_MODESET  3u                        /* the set_mode / mode_state hooks exist only in an ABI-3 table of at least N48_DISP_OPS_SIZE3 bytes */
#define N48_DISP_OPS_SIZE3    88u                       /* ABI 3: the 72 bytes of ABI 1/2 + set_mode + mode_state */
#define N48_DISP_ABI_MIN      1u                        /* the oldest table the monitor B's framebuffer (index 1) still accepts: an ABI-1 bring-up kext (0.0.652..657) publishes index 1 only */
#define N48_DISP_ABI_MULTI    2u                        /* index 2 (the monitor A) needs a bring-up kext that speaks ABI 2: an ABI-1 table is refused cleanly (N48_DOV_ABI) */
#define N48_DISP_OPS_MAGIC    0x4438344Eu               /* 'N48D' little-endian (N = 0x4E is the low byte) */
#define N48_DISP_OPS_MIN      72u                       /* ABI 1 and 2: every consumer requires at least this much */

/* Current local monitor B mode: 1920x1080 at 60 Hz, 148.50 MHz, 2200 x 1125 total; the older 1440p fixture no longer describes this contract */
#define N48_DISP_INDEX        1u
#define N48_DISP_OTG          2u
#define N48_DISP_DDC_LINE     3u
#define N48_DISP_W            1920u /* local HDMI-D 1080p */
#define N48_DISP_H            1080u /* local HDMI-D 1080p */
#define N48_DISP_PITCH        7680u /* local HDMI-D 1080p */
#define N48_DISP_FMT_ARGB8888 1u                        /* SURFACE_CONFIG 8; the kext's fill is 0xFFRRGGBB */
#define N48_DISP_PIXHZ        148500000ull /* local HDMI-D 1080p */
#define N48_DISP_HTOTAL       2200ull /* local HDMI-D 1080p */
#define N48_DISP_VTOTAL       1125ull /* local HDMI-D 1080p */
#define N48_DISP_REFRESH1616  ((uint32_t)((N48_DISP_PIXHZ << 16) / (N48_DISP_HTOTAL * N48_DISP_VTOTAL)))   /* 16.16 fixed point, exactly 60 Hz */
#define N48_DISP_BYTES        8294400ull /* local HDMI-D 1080p */
#define N48_DISP_EDID_BLOCKS  2u
#define N48_DISP_EDID_BYTES   256u

/* 0.0.658 (ABI 2): the monitor A SINK-B's mode (instance 1 = display index 2): 1920x1080 @ 60 Hz, 148.50 MHz, 2200 x 1125 total, DDC line 2. The aperture is the exact frame (8,294,400 = 2025 pages); the allocation behind it is 127 x 64 KiB = 8,323,072 bytes. */
#define N48_DISPA_INDEX       2u
#define N48_DISPA_OTG         1u
#define N48_DISPA_DDC_LINE    2u
#define N48_DISPA_W           1920u
#define N48_DISPA_H           1080u
#define N48_DISPA_PITCH       7680u                     /* 1920 * 4 */
#define N48_DISPA_PIXHZ       148500000ull
#define N48_DISPA_HTOTAL      2200ull
#define N48_DISPA_VTOTAL      1125ull
#define N48_DISPA_REFRESH1616 0x3C0000u                 /* exactly 60 Hz = (148500000 << 16) / (2200 * 1125) */
#define N48_DISPA_BYTES       8294400ull                /* 1920 * 1080 * 4 */
#define N48_DISP_INST_MONA    1u                        /* the disp2 instances (navi48_disp2.h N48D2_INST_*): the monitor A is INSTANCE 1 but display INDEX 2, the monitor B instance 2 but index 1 (correction 6): ONE table maps them */
#define N48_DISP_INST_MONB    2u

/* flags (N48DispOps.flags): none defined in ABI 1 and 2 (0).
   ABI 3: N48_DISP_FLAG_MODESET = the bring-up kext has a QUALIFIED mode transition behind set_mode (DML plan, secondary-only clock/PHY programming, independent 60 Hz
   recovery). Until it is set, the framebuffer offers the snapshot's one mode and nothing else. No build sets it yet (0.0.665: no backend). */
#define N48_DISP_FLAG_MODESET 0x1u
#define N48_DISP_FLAG_TRIAL165 0x4u /* explicit separate one-shot165 experiment */
#define N48_DISP_FLAG_TRIAL144 0x2u /* explicit one-shot experiment; no automatic recovery */
/* trace events (framebuffer -> bring-up; the bring-up kext decides what to log) */
#define N48_DTR_START_OK      1u    /* a = the framebuffer object */
#define N48_DTR_START_REFUSED 2u    /* a = the N48_DSV_* / start verdict */
#define N48_DTR_POWER         3u    /* a = the power state recorded */
#define N48_DTR_ENABLE        4u    /* enableController */
#define N48_DTR_SETMODE       5u    /* a = mode id, b = depth */
#define N48_DTR_SETMODE_DONE  6u    /* ABI 3: a = mode id, b = the N48_DSM_* verdict (or the hook's N48_SMR_* in the high 32 bits when it ran) */
#define N48_DTR_MODELIST      7u    /* ABI 4: a = rows taken from mode_at, b = rows dropped (0xFFFFFFFF = row 0 was not the snapshot: the single-mode list) */
#define N48_DTR_CONNECT       8u    /* ABI 5: a = the generation taken (bit 63: the new snapshot / list was refused and the old one stays), b = N48_DCS_* | rows << 8 | verdict << 32 */
#define N48_DTR_AUX_HDR       9u    /* aux 0.0.24 -> bring-up 0.1.154, before the mode list is asked: this aux answers HDR10 twin rows (a = 1). Without it the list has none */

/* ABI 3: what set_mode returns. `*modeNow` is ALWAYS written with the mode the display is verified to scan after the call (0 = unknown).
   A success-or-error answer cannot describe a rollback or an unverified restore, so the hook names each outcome. */
#define N48_SMR_OK        0u    /* the requested mode is scanning and verified: *modeNow == the requested id */
#define N48_SMR_REFUSED   1u    /* nothing was touched: *modeNow == the mode before the call */
#define N48_SMR_BUSY      2u    /* a transition or recovery is running: nothing was touched */
#define N48_SMR_RESTORED  3u    /* the switch failed after a mutation; the saved mode was restored AND verified: *modeNow == that mode */
#define N48_SMR_FAILED    4u    /* the restore could not be verified: the secondary state is unknown (*modeNow == 0), the backend latched and refuses every later request */
/* ABI 3: mode_state flags. The backend's watchdog may move the display back after set_mode returned N48_SMR_OK; mode_state is how the framebuffer learns it. */
#define N48_MST_BUSY      0x1u  /* a transition or recovery is running */
#define N48_MST_FAILED    0x2u  /* latched failure: state unknown */
#define N48_MST_RECOVERED 0x4u  /* the watchdog restored the saved mode after a committed switch */

struct N48DispSnap {
    uint32_t index;          /*   0  the display index: N48_DISP_INDEX (1, the monitor B) or N48_DISPA_INDEX (2, the monitor A, ABI 2); the geometry below is the n48disp_geom_for_index() row of this index */
    uint32_t otg;            /*   4  the monitor B: 2 (OTG2 / HUBP2 / DIG3); the monitor A: 1 (OTG1 / HUBP1 / DIG2) */
    uint32_t ddcLine;        /*   8  the monitor B: 3; the monitor A: 2 */
    uint32_t w;              /*  12  active width from the indexed geometry row */
    uint32_t h;              /*  16  active height from the indexed geometry row */
    uint32_t pitchBytes;     /*  20  byte pitch from the indexed geometry row */
    uint32_t fmt;            /*  24  N48_DISP_FMT_ARGB8888 */
    uint32_t refresh1616;    /*  28  N48_DISP_REFRESH1616 / N48_DISPA_REFRESH1616 */
    uint64_t pixHz;          /*  32  pixel clock from the indexed geometry row */
    uint64_t aperPhys;       /*  40  bar0Phys + off[0]: the CPU-visible address of buffer A (64 KiB aligned) */
    uint64_t aperLen;        /*  48  N48_DISP_BYTES / N48_DISPA_BYTES: the exact frame (the allocation behind it is a multiple of 64 KiB) */
    uint64_t mcA;            /*  56  the MC address of buffer A (what HUBP2 scans) */
    uint64_t mcB;            /*  64  the MC address of buffer B (never scanned in M5) */
    uint32_t edidLen;        /*  72  256 */
    uint8_t  edid[256];      /*  76  blocks 0 and 1 of the display, read over its DDC line (the monitor B: 3, the monitor A: 2) */
};                           /* 336 (8-byte padded) */

struct N48DispOps {
    uint32_t magic;          /*   0  N48_DISP_OPS_MAGIC */
    uint32_t abi;            /*   4  N48_DISP_ABI */
    uint32_t size;           /*   8  sizeof(struct N48DispOps) as built into the bring-up kext */
    uint32_t kext_build;     /*  12  the bring-up kext build (658 = 0.0.658) */
    uint32_t flags;          /*  16  0 */
    uint32_t rsv;            /*  20  0 */
    int  (*snapshot)(void *nub, struct N48DispSnap *out);   /*  24  copies the IMMUTABLE snapshot OF THAT NUB (one nub per display index); 0 = ok, non-zero = refused (not one of our nubs / none published) */
    int  (*power)(void *nub, uint32_t state);               /*  32  M5: logs only (the monitor B keeps its last image); 0 = ok */
    void (*trace)(uint32_t ev, uint64_t a, uint64_t b);     /*  40  N48_DTR_*; NULL = silent */
    void *flip;              /*  48  NULL in ABI 1; M6: int (*flip)(void *nub, uint32_t idx) */
    void *flip_status;       /*  56  NULL in ABI 1; M6: int (*flip_status)(void *nub, uint64_t *out) */
    void *vbl_sample;        /*  64  NULL in ABI 1; M6: int (*vbl_sample)(void *nub, uint64_t *out) */
    int  (*set_mode)(void *nub, uint32_t modeId, uint32_t *modeNow);      /*  72  ABI 3: switch THAT NUB's display to mode id (n48disp_mode_for_id); returns N48_SMR_*, writes *modeNow */
    int  (*mode_state)(void *nub, uint32_t *modeNow, uint32_t *flags);   /*  80  ABI 3: the mode scanning now (0 = unknown) and N48_MST_*; 0 = answered
                                                                   Both are read only through n48disp_set_mode_hook (an ABI-1/2 table is 72 bytes: these members are past its end) */
};                           /*  88 */

#ifdef __cplusplus
static_assert(sizeof(struct N48DispSnap) == 336, "N48DispSnap is 336 bytes");
static_assert(__builtin_offsetof(struct N48DispSnap, edidLen) == 72 && __builtin_offsetof(struct N48DispSnap, edid) == 76, "N48DispSnap: edid at 76");
static_assert(sizeof(struct N48DispOps) == N48_DISP_OPS_SIZE3, "N48DispOps ABI 3 is 88 bytes (ABI 1 and 2: the first 72)");
static_assert(__builtin_offsetof(struct N48DispOps, snapshot) == 24 && __builtin_offsetof(struct N48DispOps, flip) == 48, "N48DispOps: hooks at 24, M6 placeholders at 48");
static_assert(__builtin_offsetof(struct N48DispOps, set_mode) == N48_DISP_OPS_MIN && __builtin_offsetof(struct N48DispOps, mode_state) == 80, "N48DispOps: set_mode at 72, mode_state at 80");
#else
_Static_assert(sizeof(struct N48DispSnap) == 336, "N48DispSnap is 336 bytes");
_Static_assert(sizeof(struct N48DispOps) == N48_DISP_OPS_SIZE3, "N48DispOps ABI 3 is 88 bytes (ABI 1 and 2: the first 72)");
#endif

/* ---- the per-index geometry table (0.0.658, ABI 2): the ONE table that maps a disp2 instance to its display index, OTG, DDC line and mode (spec correction 6). Both kexts and the CLI compile it. ---------------------------------------- */
struct N48DispGeom {
    uint32_t index, inst, otg, ddcLine, w, h, pitchBytes, fmt, refresh1616;
    uint64_t pixHz, aperLen;
};
/* 1 when `index` is a known display index (1 = the monitor B on instance 2 / OTG2 / DDC line 3, 2 = the monitor A on instance 1 / OTG1 / DDC line 2) and *g is filled; 0 otherwise (g untouched) */
static inline int n48disp_geom_for_index(uint32_t index, struct N48DispGeom *g)
{
    if (!g) return 0;
    if (index == N48_DISP_INDEX) {
        g->index = N48_DISP_INDEX; g->inst = N48_DISP_INST_MONB; g->otg = N48_DISP_OTG; g->ddcLine = N48_DISP_DDC_LINE; g->w = N48_DISP_W; g->h = N48_DISP_H; g->pitchBytes = N48_DISP_PITCH;
        g->fmt = N48_DISP_FMT_ARGB8888; g->refresh1616 = N48_DISP_REFRESH1616; g->pixHz = N48_DISP_PIXHZ; g->aperLen = N48_DISP_BYTES;
        return 1;
    }
    if (index == N48_DISPA_INDEX) {
        g->index = N48_DISPA_INDEX; g->inst = N48_DISP_INST_MONA; g->otg = N48_DISPA_OTG; g->ddcLine = N48_DISPA_DDC_LINE; g->w = N48_DISPA_W; g->h = N48_DISPA_H; g->pitchBytes = N48_DISPA_PITCH;
        g->fmt = N48_DISP_FMT_ARGB8888; g->refresh1616 = N48_DISPA_REFRESH1616; g->pixHz = N48_DISPA_PIXHZ; g->aperLen = N48_DISPA_BYTES;
        return 1;
    }
    return 0;
}
/* the display index of a disp2 instance: instance 2 (the monitor B) -> 1, instance 1 (the monitor A) -> 2, anything else -> 0 (none) */
static inline uint32_t n48disp_index_for_inst(uint32_t inst)
{
    return inst == N48_DISP_INST_MONB ? N48_DISP_INDEX : inst == N48_DISP_INST_MONA ? N48_DISPA_INDEX : 0u;
}

/* ---- the status of the bring-up kext's verb `fbpublish 1|2` (accel action 105; out[0]); the CLI (navi48test.c) prints them with n48disp_fbp_name -------------------------------------------------------------------- */
#define N48_FBP_OK              0u
#define N48_FBP_BAD_ARG         1u
#define N48_FBP_OFF             2u
#define N48_FBP_NO_DEVICE       3u
#define N48_FBP_BUSY            4u
#define N48_FBP_NOT_HELD        5u
#define N48_FBP_EXISTS          6u
#define N48_FBP_PIPE_ADOPTED    7u
#define N48_FBP_WS_OPEN         8u
#define N48_FBP_GATE            9u
#define N48_FBP_EDID_READ       10u
#define N48_FBP_EDID_BAD        11u
#define N48_FBP_EDID_MISMATCH   12u
#define N48_FBP_APERTURE        13u
#define N48_FBP_SNAPSHOT        14u
#define N48_FBP_PUBLISH_FAILED  15u
#define N48_FBP_METAL_NUB       16u    /* 0.0.653: the Metal nub was already published this boot (the accelerator and its display machine may exist) */
#define N48_FBP_COUNT           17u
static inline const char *n48disp_fbp_name(uint32_t s)
{
    switch (s) {
    case N48_FBP_OK: return "OK: the display nub is published (Navi48DisplayIndex 1 for `fbpublish 2` = the monitor B, 2 for `fbpublish 1` = the monitor A); the aux framebuffer may now match it";
    case N48_FBP_BAD_ARG: return "bad argument (fbpublish 2 = the monitor B, fbpublish 1 = the monitor A: the disp2 instance, nothing else)";
    case N48_FBP_OFF: return "boot-arg navi48-fb2 is not 1: the verb is OFF, nothing was touched";
    case N48_FBP_NO_DEVICE: return "no bound display layer (BAR5 / IP discovery / allowlist not armed)";
    case N48_FBP_BUSY: return "another disp2 / fbpublish call is running";
    case N48_FBP_NOT_HELD: return "the plane of this instance is not HELD (run plane, show, fbhold on the same instance first): REFUSED, no register was read";
    case N48_FBP_EXISTS: return "this instance's display nub is already published (there is no withdraw in M5: reboot)";
    case N48_FBP_PIPE_ADOPTED: return "the display pipe is adopted (pipeadopt): the accelerator's display machine could give one of our frames to the DP; REFUSED, nothing was read";
    case N48_FBP_WS_OPEN: return "a WindowServer native session is open: REFUSED, nothing was read";
    case N48_FBP_GATE: return "a live gate failed (EARLIEST_INUSE is not buffer A, FLIP_PENDING, underflow, SEG_ALLOC_ERR, TIMEOUT, ODM underflow, a VM fault or DET): REFUSED";
    case N48_FBP_EDID_READ: return "the display's EDID could not be read over its DDC line (the monitor B: line 3, the monitor A: line 2; blocks 0 and 1): REFUSED";
    case N48_FBP_EDID_BAD: return "an EDID block has a wrong checksum, or block 0 lacks the EDID header: REFUSED";
    case N48_FBP_EDID_MISMATCH: return "EDID block 0 differs from (or RDNA4FB's EDID,DDC<line> property is missing for) the one RDNA4FB published (the monitor B: EDID,DDC3, the monitor A: EDID,DDC2): REFUSED";
    case N48_FBP_APERTURE: return "the aperture (BAR0 physical + buffer A's offset, the exact frame: 14,745,600 bytes for the monitor B, 8,294,400 for the monitor A) is misaligned or outside BAR0: REFUSED";
    case N48_FBP_SNAPSHOT: return "the snapshot failed its validation: REFUSED, nothing published";
    case N48_FBP_PUBLISH_FAILED: return "the nub could not be created or attached";
    case N48_FBP_METAL_NUB: return "the Metal nub was already published this boot (the accelerator's display machine could give one of our frames to the DP): REFUSED, nothing was read; reboot, run fbpublish before any Metal publish";
    default: return "unknown";
    }
}

/* ---- the shared decisions (both sides compile these; the host tests drive them) ---------------------------------------------------------------------------------------------------- */

/* ops-table verdicts (the framebuffer's start refuses anything but N48_DOV_OK) */
#define N48_DOV_OK        0u
#define N48_DOV_NULL      1u
#define N48_DOV_MAGIC     2u
#define N48_DOV_ABI       3u
#define N48_DOV_SIZE      4u
#define N48_DOV_MISSING   5u    /* snapshot / power hook absent */
static inline uint32_t n48disp_ops_check(const struct N48DispOps *o)
{
    if (!o) return N48_DOV_NULL;
    if (o->magic != N48_DISP_OPS_MAGIC) return N48_DOV_MAGIC;
    if (o->abi < N48_DISP_ABI_MIN) return N48_DOV_ABI;             /* append-only: ABI 1 and every newer abi are accepted (the monitor B's index 1) */
    if (o->size < N48_DISP_OPS_MIN) return N48_DOV_SIZE;
    if (!o->snapshot || !o->power) return N48_DOV_MISSING;
    return N48_DOV_OK;
}

/* 0.0.658: the ops check FOR A DISPLAY INDEX: index 2 (the monitor A) additionally needs ABI >= 2, so an ABI-1 bring-up kext (0.0.652..657, which knows no monitor A geometry) is refused cleanly with N48_DOV_ABI.
   An unknown index (neither 1 nor 2) is refused with N48_DOV_ABI too (the framebuffer was matched to a nub this build does not know). */
static inline uint32_t n48disp_ops_check_for(const struct N48DispOps *o, uint32_t index)
{
    const uint32_t v = n48disp_ops_check(o);
    if (v != N48_DOV_OK) return v;
    if (index == N48_DISP_INDEX) return N48_DOV_OK;
    if (index == N48_DISPA_INDEX) return o->abi >= N48_DISP_ABI_MULTI ? N48_DOV_OK : N48_DOV_ABI;
    return N48_DOV_ABI;
}

/* EDID: one 128-byte block sums to 0 (mod 256); block 0 also starts 00 FF FF FF FF FF FF 00 */
static inline int n48disp_edid_sum_ok(const uint8_t *b)
{
    unsigned i; uint32_t s = 0;
    for (i = 0; i < 128u; i++) s += b[i];
    return (s & 0xFFu) == 0u;
}
static inline int n48disp_edid_header_ok(const uint8_t *b)
{
    return b[0] == 0x00 && b[1] == 0xFF && b[2] == 0xFF && b[3] == 0xFF && b[4] == 0xFF && b[5] == 0xFF && b[6] == 0xFF && b[7] == 0x00;
}

/* snapshot verdicts: 0 = valid, else the first thing that is wrong. The bring-up kext builds the snapshot and calls this BEFORE publishing; the framebuffer calls it again before it starts. */
#define N48_DSV_OK          0u
#define N48_DSV_NULL        1u
#define N48_DSV_INDEX       2u
#define N48_DSV_GEOMETRY    3u    /* otg / ddcLine / w / h / pitch / fmt / refresh / pixel clock / aperture length */
#define N48_DSV_APERTURE    4u    /* aperPhys zero, not 64 KiB aligned, or wrapping */
#define N48_DSV_MC          5u    /* mcA zero / not 64 KiB aligned / equal to mcB / mcB zero or not aligned */
#define N48_DSV_EDID_LEN    6u
#define N48_DSV_EDID_SUM    7u    /* a block's checksum is wrong */
#define N48_DSV_EDID_HDR    8u    /* block 0 lacks the EDID header */
static inline uint32_t n48disp_snap_valid(const struct N48DispSnap *s)
{
    struct N48DispGeom g;
    if (!s) return N48_DSV_NULL;
    if (!n48disp_geom_for_index(s->index, &g)) return N48_DSV_INDEX;       /* 0.0.658: index 1 = the monitor B (2560x1440), index 2 = the monitor A (1920x1080); anything else is refused */
    if (s->otg != g.otg || s->ddcLine != g.ddcLine || s->w != g.w || s->h != g.h || s->pitchBytes != g.pitchBytes ||
        s->fmt != g.fmt || s->refresh1616 != g.refresh1616 || s->pixHz != g.pixHz || s->aperLen != g.aperLen) return N48_DSV_GEOMETRY;
    if (s->aperPhys == 0u || (s->aperPhys & 0xFFFFull) != 0u || s->aperPhys + s->aperLen < s->aperPhys) return N48_DSV_APERTURE;
    if (s->mcA == 0u || (s->mcA & 0xFFFFull) != 0u || s->mcB == 0u || (s->mcB & 0xFFFFull) != 0u || s->mcA == s->mcB) return N48_DSV_MC;
    if (s->edidLen != N48_DISP_EDID_BYTES) return N48_DSV_EDID_LEN;
    if (!n48disp_edid_header_ok(s->edid)) return N48_DSV_EDID_HDR;
    if (!n48disp_edid_sum_ok(s->edid) || !n48disp_edid_sum_ok(s->edid + 128)) return N48_DSV_EDID_SUM;
    return N48_DSV_OK;
}

/* ---- ABI 3: the display modes (0.0.665) ----------------------------------------------------------------------------------------------------------------------------------------------------------------
   Mode id 1 is ALWAYS the snapshot's own mode (the geometry row: what the plane scans now). Ids 2.. are the QUALIFIED extra timings: a fixed table, one row per id, so an id means the same
   timing on both sides whatever order the EDID lists them in. A row exists only for the display index its qualification covers: the monitor B (index 1, OTG2/HDMI) beside the 4K60 DP main,
   rows from the sink's own EDID DTDs and the host DML plan (work/high-refresh/card-data/dml-plan-4k60-1080p165.json: all three fit DET 192/192 KiB and the live 600 MHz DISPCLK/DPPCLK).
   The framebuffer offers a row only when (a) the ops table has N48_DISP_FLAG_MODESET and a set_mode hook (n48disp_set_mode_hook) AND (b) the snapshot's EDID carries that exact DTD. */
struct N48DispMode {
    uint32_t id, index, w, h, htotal, vtotal, refresh1616;
    uint64_t pixHz;
};
#define N48_DISP_MODE_LIVE    1u    /* the snapshot's mode */
#define N48_DISP_MODE_FIRST_X 2u    /* the first extra id */
#define N48_DISP_MODE_MAX     4u    /* the last id of this build: 2 = 120 Hz, 3 = 144 Hz, 4 = 165 Hz (the monitor B) */
static inline uint32_t n48disp_refresh1616(uint64_t pixHz, uint64_t htotal, uint64_t vtotal)
{
    return (htotal == 0u || vtotal == 0u) ? 0u : (uint32_t)((pixHz << 16) / (htotal * vtotal));
}
/* 1 and *m filled when `id` is a mode of display `index`; 0 otherwise (m untouched). Id 1 comes from the geometry table (totals included), never from the snapshot's own fields. */
/* Validated CTA HDMI Forum VSDB; reject malformed/checksum-bad snapshots. */
static inline int n48disp_sink165(const uint8_t *e, uint32_t len) {
 if (!e || len != 256u || e[126] < 1u) return 0;
 for (unsigned block=0;block<2;++block) { unsigned sum=0; for(unsigned j=0;j<128;++j) sum+=e[block*128+j]; if(sum&255u)return 0; }
 const uint8_t *x=e+128; const unsigned end=x[2];
 if(x[0]!=2 || end<4 || end>127)return 0;
 int found=0;
 for(unsigned off=4;off<end;) {
  const unsigned tag=x[off]>>5, n=x[off]&31u; ++off;
  if(off+n>end)return 0;
  if(tag==3 && n>=7 && x[off]==0xd8 && x[off+1]==0x5d && x[off+2]==0xc4 &&
     x[off+3]>=1 && (x[off+5]&0x80u) && (unsigned)x[off+4]*5000u>=389880u)found=1;
  off+=n;
 }
 return found;
}
static inline int n48disp_mode_for_id(uint32_t index, uint32_t id, struct N48DispMode *m)
{
    /* the monitor B's EDID DTDs (Gigabyte GB-2717FF, EDID sha256 573e64b5...): 288.79 MHz 2080x1157, 328.43 MHz 2040x1118, 389.88 MHz 2080x1136 */
    static const struct { uint32_t id, index, htotal, vtotal; uint64_t pixHz; } x[] = {
        { 2u, N48_DISP_INDEX, 2080u, 1157u, 288790000ull },
        { 3u, N48_DISP_INDEX, 2040u, 1118u, 328430000ull },
        { 4u, N48_DISP_INDEX, 2080u, 1136u, 389880000ull },
    };
    struct N48DispGeom g;
    unsigned i;
    if (!m || !n48disp_geom_for_index(index, &g)) return 0;
    if (id == N48_DISP_MODE_LIVE) {
        uint64_t ht = index == N48_DISP_INDEX ? N48_DISP_HTOTAL : N48_DISPA_HTOTAL, vt = index == N48_DISP_INDEX ? N48_DISP_VTOTAL : N48_DISPA_VTOTAL;
        m->id = id; m->index = index; m->w = g.w; m->h = g.h; m->htotal = (uint32_t)ht; m->vtotal = (uint32_t)vt; m->refresh1616 = g.refresh1616; m->pixHz = g.pixHz;
        return 1;
    }
    for (i = 0; i < sizeof(x) / sizeof(x[0]); i++) {
        if (x[i].id != id || x[i].index != index) continue;
        m->id = id; m->index = index; m->w = g.w; m->h = g.h; m->htotal = x[i].htotal; m->vtotal = x[i].vtotal;
        m->refresh1616 = n48disp_refresh1616(x[i].pixHz, x[i].htotal, x[i].vtotal); m->pixHz = x[i].pixHz;
        return 1;
    }
    return 0;
}
/* 1 when the 256-byte EDID has a progressive DTD (block 0 descriptors at 54/72/90/108, or the CTA-861 extension's DTDs from its offset byte) with exactly m's pixel clock (10 kHz units),
   active size and totals. Bytes outside 0..255 are never read. */
static inline int n48disp_edid_has_mode(const uint8_t *edid, uint32_t edidLen, const struct N48DispMode *m)
{
    unsigned blk, o;
    if (!edid || !m || edidLen != N48_DISP_EDID_BYTES || m->pixHz % 10000u != 0u) return 0;
    for (blk = 0; blk < 2u; blk++) {
        const uint8_t *b = edid + blk * 128u;
        unsigned first = 54u, last = 108u;
        if (blk == 1u) {
            if (b[0] != 0x02u || b[2] < 4u || b[2] > 127u - 18u) continue;
            first = b[2]; last = 127u - 18u;
        }
        for (o = first; o <= last; o += 18u) {
            const uint8_t *d = b + o;
            uint32_t pc = (uint32_t)d[0] | ((uint32_t)d[1] << 8);
            uint32_t ha = d[2] | ((uint32_t)(d[4] >> 4) << 8), hb = d[3] | ((uint32_t)(d[4] & 15u) << 8);
            uint32_t va = d[5] | ((uint32_t)(d[7] >> 4) << 8), vb = d[6] | ((uint32_t)(d[7] & 15u) << 8);
            if (pc == 0u) { if (blk == 1u) break; continue; }   /* block 0: a display descriptor; the extension: the end of its DTD list */
            if ((d[17] & 0x80u) != 0u) continue;               /* interlaced */
            if ((uint64_t)pc * 10000u == m->pixHz && ha == m->w && va == m->h && ha + hb == m->htotal && va + vb == m->vtotal) return 1;
        }
    }
    return 0;
}
/* the set_mode hook of an ABI-3 table that advertises N48_DISP_FLAG_MODESET AND has mode_state too (a backend that can roll back must be able to say so);
   NULL for anything else. The hook members are read only when the table says it is at least 88 bytes. */
typedef int (*n48disp_set_mode_fn)(void *nub, uint32_t modeId, uint32_t *modeNow);
typedef int (*n48disp_mode_state_fn)(void *nub, uint32_t *modeNow, uint32_t *flags);
static inline n48disp_set_mode_fn n48disp_set_mode_hook(const struct N48DispOps *o)
{
    if (n48disp_ops_check(o) != N48_DOV_OK || o->abi < N48_DISP_ABI_MODESET || o->size < N48_DISP_OPS_SIZE3 || (o->flags & N48_DISP_FLAG_MODESET) == 0u) return 0;
    return o->mode_state ? o->set_mode : 0;
}
static inline n48disp_mode_state_fn n48disp_mode_state_hook(const struct N48DispOps *o)
{
    return n48disp_set_mode_hook(o) ? o->mode_state : 0;
}
static inline uint32_t n48disp_mode_options(const struct N48DispOps *o)
{
    return n48disp_set_mode_hook(o) ? (o->flags & (N48_DISP_FLAG_MODESET | N48_DISP_FLAG_TRIAL144 | N48_DISP_FLAG_TRIAL165)) : 0u;
}
/* setDisplayMode verdicts */
#define N48_DSM_CURRENT    0u    /* the mode already scanning: nothing to do */
#define N48_DSM_SWITCH     1u    /* an offered mode other than the current one: call the hook */
#define N48_DSM_BAD_DEPTH  2u
#define N48_DSM_NOT_OFFERED 3u   /* not in this framebuffer's list (unknown id, other index, no EDID DTD, or no MODESET backend) */
/* ---- ABI 4 (aux 0.0.10, bring-up 0.0.865; roadmap-4k160 C3 S2c): a SECOND table behind its OWN symbol -------------------------------------------------------------------------------------------------
   Why a second table and not a longer first one: an aux 0.0.9 that is handed mode_state answers it cannot place (a mode id outside its compiled list) latches "unknown" and stops answering
   getCurrentDisplayMode. So the old symbol keeps returning exactly what it returned (aux 0.0.9 and every bring-up kext before 0.0.865 behave as before), and an aux >= 0.0.10 asks the new symbol
   first; when the nub does not know it, the aux falls back to the old symbol and is aux 0.0.9 byte for byte.
   What ABI 4 changes: NOTHING about a display is compiled into the aux kext any more. The geometry of the snapshot is judged by bounds (n48disp_snap_valid4), not by the per-index table; the mode
   list comes from the bring-up kext, one row per call (mode_at), each row with its own size, pitch and refresh; EDID blocks past the snapshot's two come from a hook; display indices 1..4.
   The framebuffer stays THIN: it asks once at start, keeps the answers, and touches no register. */
#define N48_DISP_FN_SYMBOL4    "n48.disp.ops4"
#define N48_DISP_OPS4_MAGIC    0x3438344Eu               /* 'N484' little-endian */
#define N48_DISP_ABI4          4u
#define N48_DISP_OPS4_SIZE     104u
#define N48_DISP_MODES4_MAX    64u
#define N48_DISP_INDEX4_MAX    4u
#define N48_DM4_VALID          0x1u                      /* every offered row has it */
#define N48_DM4_SAFE           0x2u
#define N48_DM4_DEFAULT        0x4u
#define N48_DM4_VRR            0x8u                      /* 0.1.149: a Variable (Adaptive-Sync) copy of a fixed row; bits 16..23 = the range's bottom in Hz (aux 0.0.23 answers its timing) */
#define N48_DM4_VRR_MIN(f)     (((f) >> 16) & 0xffu)
#define N48_DM4_HDR            0x10u                     /* 0.1.154: an HDR10 twin of a row (fixed or Variable) of a DisplayPort monitor whose EDID has the HDR static metadata block with ST 2084: id | N48_DM4_HDR_ID, the other fields its row's. Listed only after the aux said N48_DTR_AUX_HDR (aux 0.0.24 answers every row's timing and publishes the HDR10 range) */
#define N48_DM4_HDR_ID         0x2000u                   /* above the Variable bit (0x1000) of Navi48VrrEdid.h */
/* ---- ABI 5 (aux 0.0.13, bring-up 0.0.917; roadmap-4k160 L2: the display CHANGES while macOS runs) -----------------------------------------------------------------------------------------------
   The table keeps its symbol, magic and size: two of the three reserved members get a meaning, `abi` says 5. An aux <= 0.0.12 never reads them (it is aux 0.0.12 byte for byte); an aux 0.0.13
   on a bring-up kext < 0.0.917 finds them NULL and is aux 0.0.12 as well.
   What may change behind a nub: the display (its EDID, the refresh of mode 1, the mode list) and whether one is there at all. What may NOT: the plane (index, pipe, size, pitch, buffers):
   n48disp_snap_same_plane. The framebuffer takes a change in three moves: the callback only raises IOFramebuffer's connect-change interrupt; IOGraphics then asks kConnectionChanged /
   kConnectionCheckEnable under its own lock, and THERE the framebuffer asks snapshot + mode_at again and answers "enabled" from N48_DCS_ONLINE. */
#define N48_DISP_ABI5          5u
#define N48_DCS_ONLINE         0x1u                      /* a display answers on the link (macOS shows the display); clear = macOS takes the display out of the desktop */
typedef void (*N48DispWatchFn)(void *ctx, uint32_t generation);
struct N48DispMode4 {
    uint32_t id;             /*  0  1 = the mode the snapshot describes (what the plane scans when the framebuffer starts); any other id is the bring-up kext's, stable for the boot */
    uint32_t w, h;           /*  4  active size */
    uint32_t pitchBytes;     /* 12  bytes per row of the scanned buffer in this mode */
    uint32_t refresh1616;    /* 16  16.16 Hz */
    uint32_t flags;          /* 20  N48_DM4_* */
    uint32_t htotal, vtotal; /* 24  the raster (information) */
    uint64_t pixHz;          /* 32  pixel clock (information) */
};                           /* 40 */
/* 0.1.133: one hardware-cursor request (the cursor hook of N48DispOps4). Coordinates are the DRAWING's pixels (the mode macOS runs, drawW x drawH),
   the image's top-left corner (the hot spot already taken off); the image is w x h ARGB8888 (straight alpha, 0xAARRGGBB), rows of w pixels, at most 128 x 128. */
#define N48_DISP4_FLAG_CURSOR 0x100u     /* the table's cursor hook works for this display */
#define N48_DCUR_PROBE 0u                /* may the hook be used now: no register is written */
#define N48_DCUR_IMAGE 1u                /* a new image (and visibility); the position stays */
#define N48_DCUR_STATE 2u                /* position + visibility */
#define N48_DCUR_MAX   128u
struct N48DispCursor {
    uint32_t size;           /*   0  sizeof(struct N48DispCursor) */
    uint32_t op;             /*   4  N48_DCUR_* */
    int32_t  x, y;           /*   8  STATE: the image's top-left corner in drawing pixels (may be negative) */
    uint32_t visible;        /*  16  1 = shown */
    uint32_t w, h;           /*  20  IMAGE: 1..128 */
    uint32_t drawW, drawH;   /*  28  the drawing's size (the mode macOS runs); 0 = the panel's */
    uint32_t rsv;            /*  36  0 */
    const uint32_t *pixels;  /*  40  IMAGE: w * h pixels */
};                           /*  48 */
#ifdef __cplusplus
static_assert(sizeof(struct N48DispCursor) == 48, "N48DispCursor is 48 bytes");
#endif
struct N48DispOps4 {
    uint32_t magic;          /*   0  N48_DISP_OPS4_MAGIC */
    uint32_t abi;            /*   4  N48_DISP_ABI4 (or newer: append-only) */
    uint32_t size;           /*   8  sizeof(struct N48DispOps4) as built into the bring-up kext */
    uint32_t kext_build;     /*  12  865 = 0.0.865 */
    uint32_t flags;          /*  16  0 */
    uint32_t rsv;            /*  20  0 */
    int  (*snapshot)(void *nub, struct N48DispSnap *out);                    /*  24  as ABI 1 */
    int  (*power)(void *nub, uint32_t state);                                /*  32  as ABI 1 */
    void (*trace)(uint32_t ev, uint64_t a, uint64_t b);                      /*  40  as ABI 1; NULL = silent */
    int  (*mode_at)(void *nub, uint32_t ordinal, struct N48DispMode4 *out);  /*  48  0 = row `ordinal` filled; non-zero = past the end. Ordinal 0 is ALWAYS id 1 */
    int  (*set_mode)(void *nub, uint32_t modeId, uint32_t *modeNow);         /*  56  N48_SMR_*, as ABI 3 */
    int  (*mode_state)(void *nub, uint32_t *modeNow, uint32_t *flags);       /*  64  N48_MST_*, as ABI 3 */
    int  (*edid_block)(void *nub, uint32_t block, uint8_t *out128);          /*  72  EDID block `block` (0-based) for blocks the snapshot does not hold; 0 = filled; may be NULL */
    int  (*conn_state)(void *nub, uint32_t *generation, uint32_t *flags);    /*  80  ABI 5 (NULL before): the display behind the nub NOW. *generation moves whenever macOS must look again; *flags = N48_DCS_*; 0 = answered */
    int  (*watch)(void *nub, N48DispWatchFn fn, void *ctx);                  /*  88  ABI 5 (NULL before): fn(ctx, generation) is called (thread context, never under a spin lock) after every move of the generation;
                                                                                    fn NULL = stop: when the call returns no callback is running and none follows. 0 = taken */
    int  (*cursor)(void *nub, const struct N48DispCursor *c);               /*  96  0.1.133 (NULL before; was rsv1): the hardware cursor of the display behind the nub, only with N48_DISP4_FLAG_CURSOR in flags.
                                                                                    0 = done; non-zero = not now (the caller keeps drawing the pointer in software). op PROBE writes nothing */
};                           /* 104 */
#ifdef __cplusplus
static_assert(sizeof(struct N48DispMode4) == 40, "N48DispMode4 is 40 bytes");
static_assert(sizeof(struct N48DispOps4) == N48_DISP_OPS4_SIZE && __builtin_offsetof(struct N48DispOps4, mode_at) == 48 && __builtin_offsetof(struct N48DispOps4, edid_block) == 72, "N48DispOps4 is 104 bytes");
#else
_Static_assert(sizeof(struct N48DispMode4) == 40, "N48DispMode4 is 40 bytes");
_Static_assert(sizeof(struct N48DispOps4) == N48_DISP_OPS4_SIZE, "N48DispOps4 is 104 bytes");
#endif
static inline uint32_t n48disp_ops4_check(const struct N48DispOps4 *o)
{
    if (!o) return N48_DOV_NULL;
    if (o->magic != N48_DISP_OPS4_MAGIC) return N48_DOV_MAGIC;
    if (o->abi < N48_DISP_ABI4) return N48_DOV_ABI;
    if (o->size < N48_DISP_OPS4_SIZE) return N48_DOV_SIZE;
    if (!o->snapshot || !o->power || !o->mode_at || !o->set_mode || !o->mode_state) return N48_DOV_MISSING;
    return N48_DOV_OK;
}
/* ABI 5: the table carries the two live hooks */
static inline int n48disp_ops4_live(const struct N48DispOps4 *o)
{
    return n48disp_ops4_check(o) == N48_DOV_OK && o->abi >= N48_DISP_ABI5 && o->conn_state != 0 && o->watch != 0;
}
/* ABI 5: a snapshot taken after a display change describes THE SAME PLANE as the one the framebuffer started with (everything IOFramebuffer mapped, and everything the Metal bundle routes by) */
static inline int n48disp_snap_same_plane(const struct N48DispSnap *a, const struct N48DispSnap *b)
{
    return a && b && a->index == b->index && a->otg == b->otg && a->ddcLine == b->ddcLine && a->w == b->w && a->h == b->h && a->pitchBytes == b->pitchBytes && a->fmt == b->fmt &&
           a->aperPhys == b->aperPhys && a->aperLen == b->aperLen && a->mcA == b->mcA && a->mcB == b->mcB;
}
/* The snapshot of an ABI-4 nub: judged by BOUNDS. The buffer rules (aperture, MC addresses) and the EDID rules are ABI 1's; the EDID may be one block (128) or two (256). */
static inline uint32_t n48disp_snap_valid4(const struct N48DispSnap *s)
{
    if (!s) return N48_DSV_NULL;
    if (s->index < 1u || s->index > N48_DISP_INDEX4_MAX) return N48_DSV_INDEX;
    if (s->otg > 3u || s->ddcLine > 8u || s->w < 640u || s->w > 7680u || s->h < 480u || s->h > 4320u || (s->pitchBytes & 3u) != 0u || s->pitchBytes < s->w * 4u || s->pitchBytes > 8192u * 4u ||
        s->fmt != N48_DISP_FMT_ARGB8888 || s->refresh1616 < (10u << 16) || s->refresh1616 > (500u << 16) || s->pixHz == 0u || s->aperLen < (uint64_t)s->pitchBytes * s->h) return N48_DSV_GEOMETRY;
    if (s->aperPhys == 0u || (s->aperPhys & 0xFFFFull) != 0u || s->aperPhys + s->aperLen < s->aperPhys) return N48_DSV_APERTURE;
    if (s->mcA == 0u || (s->mcA & 0xFFFFull) != 0u || s->mcB == 0u || (s->mcB & 0xFFFFull) != 0u || s->mcA == s->mcB) return N48_DSV_MC;
    if (s->edidLen != 128u && s->edidLen != N48_DISP_EDID_BYTES) return N48_DSV_EDID_LEN;
    if (!n48disp_edid_header_ok(s->edid)) return N48_DSV_EDID_HDR;
    if (!n48disp_edid_sum_ok(s->edid) || (s->edidLen == N48_DISP_EDID_BYTES && !n48disp_edid_sum_ok(s->edid + 128))) return N48_DSV_EDID_SUM;
    return N48_DSV_OK;
}
/* One row of the mode list, against the snapshot whose buffer it is scanned from: a real id, a sane size, a pitch that holds the row, a frame that fits the aperture, a refresh. */
static inline int n48disp_mode4_ok(const struct N48DispSnap *s, const struct N48DispMode4 *m)
{
    if (!s || !m || m->id == 0u || m->id > 0x7FFFFFFFu || !(m->flags & N48_DM4_VALID)) return 0;
    if (m->w < 640u || m->w > 7680u || m->h < 480u || m->h > 4320u || (m->pitchBytes & 3u) != 0u || m->pitchBytes < m->w * 4u || m->pitchBytes > 8192u * 4u) return 0;
    if ((uint64_t)m->pitchBytes * m->h > s->aperLen || m->refresh1616 < (10u << 16) || m->refresh1616 > (500u << 16)) return 0;
    return 1;
}
/* Row 0 must BE the snapshot: id 1, its size, pitch and refresh. */
static inline int n48disp_mode4_is_live(const struct N48DispSnap *s, const struct N48DispMode4 *m)
{
    return n48disp_mode4_ok(s, m) && m->id == N48_DISP_MODE_LIVE && m->w == s->w && m->h == s->h && m->pitchBytes == s->pitchBytes && m->refresh1616 == s->refresh1616;
}
#endif /* NAVI48_DISPLAY_OPS_H */
