// The HARDWARE CURSOR of the second display (pipe 1: HUBP1 CURSOR0_1, CM_CUR1), for the aux framebuffer's cursor hook
// (Navi48DisplayOps.h N48DispCursor, the nub's op6_cursor). Why: macOS draws the pointer in software on EVERY display as soon as one
// display offers no hardware cursor, and WindowServer then recomposites the whole window under the pointer on each move (Photoshop
// on the 4K: 6016 x 3384 per move). With this hook the second display offers one too.
// The programming is RDNA4FB's (proven on this card's pipe 0 at 60 Hz) and the 4K engine's (dcn41_dp_cursor.c): ADDRESS, SIZE,
// HOT_SPOT, SETTINGS (chunk handle adjust), CONTROL (REQ_MODE, mode 2, pitch 128, lines per chunk), CM FP scale 1.0, matrix bypass,
// CM control. No OTG lock: the registers are double-buffered and latch at the next VUPDATE (RDNA4FB never locked either).
// Writes ONLY the registers of kRegs (pipe 1's cursor), through the DCN allowlist, and only while the second DisplayPort link is live,
// no op of the second display runs and no sleep / wake step holds pipe 1. Off switch: NVRAM navi48-nod2cur=1.
// Lock order: gD2CurLock -> gSXLock[1] (a leaf). Called in thread context only (IOFramebuffer's setCursorImage / setCursorState).
#include "navi48_cursorscale.hpp"
#include "navi48_dp2_cursor_pair_pure.h"   // option 4 (4d): both halves of the paired 4K (pipe 1 left, pipe 3 right)
namespace d2cur {
constexpr uint32_t kCtl = 0x755u, kAddr = 0x756u, kAddrHi = 0x757u, kSize = 0x758u, kPos = 0x759u, kHot = 0x75au, kDst = 0x75cu;     // CURSOR0_1_*
constexpr uint32_t kSet = 0x72fu, kMall = 0x6d3u;                                                                                   // HUBPREQ1_CURSOR_SETTINGS, HUBP1_DCHUBP_MALL_CONFIG
constexpr uint32_t kCm = 0xe5cu, kFpG = 0xe5fu, kFpRB = 0xe60u, kMat = 0xe61u;                                                       // CM_CUR1_CURSOR0_CONTROL, FP_SCALE_BIAS_G_Y / _RB, MATRIX_MODE
constexpr uint32_t kRegs[] = { kCtl, kAddr, kAddrHi, kSize, kPos, kHot, kDst, kSet, kMall, kCm, kFpG, kFpRB, kMat };
constexpr uint32_t kCmBase = (2u << 4) | (1u << 7) | (1u << 2);      // mode 2, the working bits RDNA4FB found (0xa4)
constexpr uint32_t kFpOne = 0x3c00u;                                  // FP16 1.0
constexpr uint32_t kPixKhz = 600000u;      // DST_X_OFFSET = x * refclk / pixel clock: the fastest pipe-1 clock gives the EARLIEST deadline (a hint; early is safe)
IOLock *volatile gLock = nullptr;
uint32_t gOff = 0;                 // NVRAM navi48-nod2cur=1
uint64_t gMc = 0;                  // slot 0; slot 1 = +64 KiB
uint32_t gSlot = 2u;               // the slot the registers point at (2 = none yet)
uint32_t gW = 0, gH = 0, gCtlBase = 0;      // the programmed image (panel pixels)
uint32_t gHaveImage = 0, gPendingImage = 0; // an image is in gImg; it still has to reach the hardware
uint32_t gVisible = 0; int32_t gX = 0, gY = 0;       // what macOS asked for last (panel pixels, top-left)
uint32_t gHwVisible = 0;
uint32_t gHwPaired = 0;            // 4d: the image registers are on pipe 3 too (the descriptor of instance 1 was paired when written)
uint32_t gHwVis3 = 0, gPairChanges = 0;
uint32_t gImg[16384], gTmp[16384];          // 128 x 128: the image as programmed (pitch 128), and the scaling work area (never on the stack)
uint64_t gCheckNs = 0;
uint32_t gTest = 0, gTestImg[16384];   // A test square is on the plane (selector 36); macOS calls are recorded, not written
uint32_t gImages = 0, gStates = 0, gDeferred = 0, gRepairs = 0, gReuploads = 0, gFaults = 0, gLogs = 0;

inline bool reg_ok(uint32_t off) {
    for (uint32_t r : kRegs) if (r == off) return true;
    return n48d2c::has(n48d2c::regs(3u), off);   // 4d: pipe 3's cursor, the right half of the paired 4K (written only while paired)
}
inline uint32_t rd(uint32_t off) {
    const uint64_t a = (uint64_t)gDcn.seg[2] + off;
    if (!gDcn.dev || a >= gDcn.dev->rmmioSize / 4) return 0xffffffffu;
    return dcn_rreg(&gDcn, (uint32_t)a);
}
inline bool wr(uint32_t off, uint32_t v) {
    if (!reg_ok(off) || !gDcn.dev) return false;
    const uint64_t a = (uint64_t)gDcn.seg[2] + off;
    if (a >= gDcn.dev->rmmioSize / 4 || !dcn41_allow_write(&gDcn.allow, (uint32_t)a, v, "d2cursor")) return false;
    amdgpu::WREG32(*gDcn.dev, (uint32_t)a, v);
    return true;
}
inline bool upd(uint32_t off, uint32_t mask, uint32_t bits) {
    const uint32_t old = rd(off);
    if (old == 0xffffffffu) return false;
    const uint32_t v = (old & ~mask) | (bits & mask);
    return v == old || wr(off, v);
}
// Pipe 1 is the second DisplayPort display's and nothing else is changing it now.
inline bool pipe_ok() {
    return !gOff && gDcn.dev && __atomic_load_n(&gDcn.armed, __ATOMIC_ACQUIRE) && dp2e::gUp && dp2e::gLinkLive && !dp2e::gHdmiLive &&
           !__atomic_load_n(&dp2e::gHdmic, __ATOMIC_ACQUIRE) && !__atomic_load_n(&dp2e::gBusy, __ATOMIC_ACQUIRE) &&
           !__atomic_load_n(&gScanS3Hold, __ATOMIC_ACQUIRE) && !__atomic_load_n(&gD2S3Relight, __ATOMIC_ACQUIRE) &&
           __atomic_load_n(&gD2Pl[0].stage, __ATOMIC_ACQUIRE) == N48D2_PL_HELD && !sxEngineHeld();   // 4d: not while the engine holds the plane
}
// The 4K's pointer: at 160 Hz the kernel's cursor engine draws it (RDNA4FB hands it the image); its engine must be running, else
// offering a hardware cursor on this display would make WindowServer stop drawing a pointer the 4K cannot show. At 60 Hz RDNA4FB
// programs pipe 0 itself (proven).
inline bool main_ok() { return !gScan.dpPair.live || (gDpCursor.active && !gDpCursor.failed); }
struct Locked {
    IOLock *sx;
    Locked() : sx(gSXLock[1]) { if (sx) IOLockLock(sx); }
    ~Locked() { if (sx) IOLockUnlock(sx); }
};
// CM_BYPASS. The GOP leaves CM_CONTROL.CM_BYPASS = 1 on every lit pipe; on DCN 4.01 the cursor blend (CM_CUR0) sits inside the
// CM, so the bypass routes the stream around it: plane enabled and latched, zero cursor pixels on screen (selector 36 squares, 6 Dec 2026;
// RX4Darwin round 6 found the same and clears it). amdgpu always runs with CM_BYPASS = 0 (dpp3_enable_cm_block). Cleared only while the rest
// of the CM is the identity amdgpu leaves for an SDR RGB plane (post-CSC bypass, bias 0, no gamma, no de-alpha, HDR multiplier 1.0).
uint32_t gCmOff = 0, gCmFixes = 0, gCmRefused = 0;
uint32_t gCmRoundHold = 0, gCmRestores = 0;   // A rate operation is running: pipes 0/3 keep the GOP's CM_BYPASS = 1
inline uint32_t mpcc_top(unsigned p) { return gDcn.dev ? dcn_rreg(&gDcn, gDcn.seg[3] + p * 0x15u) & 0xfu : 0xfu; }
inline uint32_t cm_fix_pipe(unsigned p) {   // caller holds the pipe's lock (gScan.lock for 0/3, gSXLock[1] for 1)
    if (gCmOff || !gDcn.dev || mpcc_top(p) == 0xfu) return 0;
    if ((p != 1u || dpprod::second()) && __atomic_load_n(&gCmRoundHold, __ATOMIC_ACQUIRE)) return 0;   // 0.1.137; 4d: pipe 1 is the engine's then
    const uint32_t b = 0xd67u + p * 0x16bu, ctl = rd(b);
    if (ctl == 0xffffffffu || !(ctl & 1u)) return 0;
    if (rd(b + 0x1u) || rd(b + 0xeu) || rd(b + 0xfu) || rd(b + 0x10u) || rd(b + 0x5eu) || (rd(b + 0x5au) & 0x7ffffu) != 0x1f000u) {
        if (++gCmRefused <= 3u) N48LOG("cursor: CM_BYPASS left on pipe %u: the CM is not the identity (post-CSC %08x bias %08x/%08x gamma %08x de-alpha %08x HDR mult %08x)",
                                      p, rd(b + 0x1u), rd(b + 0xeu), rd(b + 0xfu), rd(b + 0x10u), rd(b + 0x5eu), rd(b + 0x5au));
        return 0;
    }
    const uint64_t a = (uint64_t)gDcn.seg[2] + b;
    if (a >= gDcn.dev->rmmioSize / 4 || !dcn41_allow_write(&gDcn.allow, (uint32_t)a, ctl & ~1u, "cmfix")) return 0;
    amdgpu::WREG32(*gDcn.dev, (uint32_t)a, ctl & ~1u);
    if (++gCmFixes <= 12u) N48LOG("cursor: CM_BYPASS cleared on pipe %u (CM_CONTROL %08x -> %08x), as amdgpu runs it: the cursor blend sits inside the CM", p, ctl, rd(b));
    return 1;
}
inline uint32_t lpc(uint32_t w) { return w <= 32u ? 4u : w <= 64u ? 3u : 2u; }
inline uint32_t ctl_base(uint32_t w) { return (lpc(w) << 24) | (1u << 16) | (2u << 8) | (1u << 2); }     // lines per chunk, pitch 128, mode 2, REQ_MODE
inline uint64_t slot_mc(uint32_t s) { return gMc + (uint64_t)s * 65536u; }
// 4d: instance 1 scans the paired 4K (HUBP1 left half, HUBP3 right half under OTG1). Caller holds gSXLock[1] (Locked).
inline bool paired_locked() { return gSXDescA.paired && gSXDescA.pInst == 3u && !gDcn.d.hubp_power_gated[3]; }
inline n48d2c::Layout layout_locked() { return n48d2c::layout(paired_locked(), gD1Geom.surf.w); }
// Everything except position and enable, for the image in `slot`, on one pipe
inline bool image_pipe(const n48d2c::Regs &g, uint64_t mc, uint32_t vis) {
    return wr(g.addrHi, (uint32_t)(mc >> 32) & 0xffffu) && wr(g.addr, (uint32_t)mc) && upd(g.size, 0x01ff01ffu, (gW << 16) | gH) &&
           upd(g.set, 0x3ffu, 0x300u) && upd(g.mall, 4u, 0u) && upd(g.ctl, 0x1f131715u, gCtlBase | vis) &&
           wr(g.fpG, kFpOne) && wr(g.fpRB, kFpOne) && upd(g.mat, 3u, 0u) && upd(g.cm, 0xffu, kCmBase | vis);
}
bool program_image(uint32_t slot) {
    const uint64_t mc = slot_mc(slot);
    Locked l;
    const n48d2c::Layout lay = layout_locked();
    bool ok = image_pipe(n48d2c::regs(1u), mc, gHwVisible);
    if (lay.count == 2u) ok = ok && image_pipe(n48d2c::regs(3u), mc, gHwVis3);
    if (ok) gHwPaired = lay.count == 2u ? 1u : 0u;
    return ok;
}
inline bool state_pipe(const n48d2c::Regs &g, const n48d2c::Place &pl, uint32_t &hwVis) {
    bool ok = upd(g.hot, 0x00ff00ffu, pl.hot) && upd(g.pos, 0x3fffffffu, pl.pos) && upd(g.dst, 0x3fffu, pl.dst);
    const uint32_t vis = pl.visible ? 1u : 0u;
    // the enables only on a change or when the hardware disagrees (a rewrite re-arms the pending latch every move)
    const bool hwOn = (rd(g.ctl) & 1u) && (rd(g.cm) & 1u);
    if (ok && (vis != hwVis || (vis != 0u) != hwOn)) {
        if (gCtlBase) ok = upd(g.ctl, 0x1f131715u, gCtlBase | vis);
        ok = ok && upd(g.cm, 0xffu, kCmBase | vis);
        if (ok) hwVis = vis;
    }
    return ok;
}
bool program_state() {
    Locked l;
    const n48d2c::Layout lay = layout_locked();
    const bool want = gVisible != 0u && gCtlBase != 0u;
    const uint32_t ph = gD1Geom.surf.h;
    bool ok = true;
    // 4d: the pairing changed since the image registers were written: pipe 3 gets them (Reprogram) or gives the cursor up (OffRight)
    switch (n48d2c::change(gHwPaired != 0u, lay.count == 2u)) {
    case n48d2c::Change::Reprogram:
        if (gSlot <= 1u && gCtlBase) ok = image_pipe(n48d2c::regs(1u), slot_mc(gSlot), gHwVisible) && image_pipe(n48d2c::regs(3u), slot_mc(gSlot), gHwVis3);
        if (ok) gHwPaired = 1u;
        if (++gPairChanges <= 8u) N48LOG("d2 cursor: the 4K is paired (pipes 1 + 3): the image on both halves: %s", ok ? "written" : "FAILED");
        break;
    case n48d2c::Change::OffRight: {
        const n48d2c::Regs g3 = n48d2c::regs(3u);
        if (!gDcn.d.hubp_power_gated[3]) ok = upd(g3.ctl, 1u, 0u) && upd(g3.cm, 1u, 0u);
        if (ok) { gHwPaired = 0u; gHwVis3 = 0u; }
        if (++gPairChanges <= 8u) N48LOG("d2 cursor: the 4K is single again (pipe 1): the right half's cursor off: %s", ok ? "ok" : "FAILED");
        break;
    }
    default: break;
    }
    const n48d2c::Place left = n48d2c::place(gX, gY, gW, gH, ph, lay.start[0], lay.width[0], want, kPixKhz);
    ok = ok && state_pipe(n48d2c::regs(1u), left, gHwVisible);
    if (lay.count == 2u && gHwPaired) {
        const n48d2c::Place right = n48d2c::place(gX, gY, gW, gH, ph, lay.start[1], lay.width[1], want, kPixKhz);
        ok = ok && state_pipe(n48d2c::regs(3u), right, gHwVis3);
    }
    return ok;
}
// Twice a second: the registers this module programmed, and a sample of the image in VRAM (a wake may lose either). Repairs once.
void check(uint64_t now) {
    if (gTest || now - gCheckNs < 500000000ull || gSlot > 1u || !gCtlBase) return;
    gCheckNs = now;
    bool two = false;
    { Locked l; (void)cm_fix_pipe(1); two = gHwPaired && paired_locked(); if (two) (void)cm_fix_pipe(3); }   // 0.1.135; 4d: both halves
    const uint64_t mc = slot_mc(gSlot);
    bool regsBad = false;
    for (uint32_t i = 0; i < (two ? 2u : 1u) && !regsBad; ++i) {
        const n48d2c::Regs g = n48d2c::regs(i ? 3u : 1u);
        regsBad = rd(g.addr) != (uint32_t)mc || (rd(g.addrHi) & 0xffffu) != ((uint32_t)(mc >> 32) & 0xffffu) ||
                  (rd(g.size) & 0x01ff01ffu) != ((gW << 16) | gH) || (rd(g.set) & 0x3ffu) != 0x300u ||
                  (rd(g.ctl) & 0x1f131714u) != gCtlBase || rd(g.fpG) != kFpOne || rd(g.fpRB) != kFpOne || (rd(g.cm) & 0xfeu) != kCmBase;
    }
    bool imgBad = false;
    if (gDcn.owner && gDcn.dev) {
        auto *ctx = gDcn.owner->bringupContext();
        if (ctx && mc >= ctx->gmc.vram_start) {
            const uint64_t off = mc - ctx->gmc.vram_start;
            for (uint32_t i = 0; i < 16384u && !imgBad; i += 257u) { uint32_t v = 0; imgBad = navi48_vram_read_mm(off + (uint64_t)i * 4u, &v, 1u) && v != gImg[i]; }
        }
    }
    if (!regsBad && !imgBad) return;
    if (imgBad) {
        const uint32_t s = gSlot ^ 1u;
        if (!amdgpu::n1c_d2cur_upload(s, gImg)) { gFaults++; return; }
        gSlot = s; gReuploads++;
    }
    gRepairs++;
    const bool ok = program_image(gSlot) && program_state();
    if (gRepairs <= 5u) N48LOG("d2 cursor: repair %u (registers %s, image %s): %s", gRepairs, regsBad ? "differed" : "ok", imgBad ? "lost, uploaded again" : "ok", ok ? "written" : "FAILED");
}
bool apply_image() {
    const uint32_t s = gSlot == 0u ? 1u : 0u;
    if (!amdgpu::n1c_d2cur_upload(s, gImg)) { if (++gFaults <= 3u) N48LOG("d2 cursor: image upload to slot %u FAILED", s); return false; }
    gSlot = s; gCtlBase = ctl_base(gW);
    bool ok = program_image(s) && program_state();
    gPendingImage = ok ? 0u : 1u;
    if (gLogs < 3u) {
        gLogs++;
        N48LOG("d2 cursor: image %u (%ux%u) in slot %u at %#llx: %s; ctl %08x addr %04x:%08x size %08x pos %08x hot %08x settings %08x cm %08x fp %08x/%08x mall %08x",
               gImages, gW, gH, s, (unsigned long long)slot_mc(s), ok ? "programmed" : "FAILED", rd(kCtl), rd(kAddrHi) & 0xffffu, rd(kAddr), rd(kSize), rd(kPos), rd(kHot), rd(kSet), rd(kCm), rd(kFpG), rd(kFpRB), rd(kMall));
    }
    return ok;
}
// panel / drawing; the drawing is what macOS runs (a HiDPI or smaller size is brought to the plane by the Metal bundle)
inline rdna4cursor::Ratio ratio(uint32_t drawW) { return rdna4cursor::ratio(gD1Geom.surf.w, drawW ? drawW : gD1Geom.surf.w); }
}   // namespace d2cur

void dp2CursorTraceLocked(const char *when);
void dp2CursorSetOff(bool off) { d2cur::gOff = off ? 1u : 0u; if (off) N48LOG("d2 cursor: OFF (NVRAM navi48-nod2cur=1): the second display offers no hardware cursor"); }

int dp2Cursor(const ::N48DispCursor *c) {
    using namespace d2cur;
    if (!c || c->size < sizeof(::N48DispCursor) || gOff) return -1;
    if (!gLock) {
        IOLock *l = IOLockAlloc();
        if (!l) return -1;
        IOLock *expect = nullptr;
        if (!__atomic_compare_exchange_n(&gLock, &expect, l, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) IOLockFree(l);
    }
    IOLockLock(gLock);
    int rc = 0;
    const bool pipe = pipe_ok();
    if (!gMc && pipe) { uint64_t mc = 0; if (amdgpu::n1c_d2cur_storage(&mc) == kIOReturnSuccess) gMc = mc; else N48LOG("d2 cursor: no VRAM for the two image slots"); }
    const rdna4cursor::Ratio r = ratio(c->drawW);
    switch (c->op) {
    case N48_DCUR_PROBE:
        rc = pipe && gMc && main_ok() ? 0 : -1;
        N48LOG("d2 cursor: probe: %s (pipe %u, storage %#llx, 4K at 160 Hz %u engine active %u failed %u; plane %ux%u, drawing %ux%u)", rc ? "REFUSED" : "ok",
               (unsigned)pipe, (unsigned long long)gMc, (unsigned)gScan.dpPair.live, (unsigned)gDpCursor.active, (unsigned)gDpCursor.failed, gD1Geom.surf.w, gD1Geom.surf.h, c->drawW, c->drawH);
        break;
    case N48_DCUR_IMAGE: {
        if (!c->pixels || !c->w || !c->h || c->w > N48_DCUR_MAX || c->h > N48_DCUR_MAX) { rc = -1; break; }
        gImages++;
        uint32_t w = c->w, h = c->h;
        const uint32_t *src = c->pixels;
        if (rdna4cursor::scaling(r) && rdna4cursor::image(c->pixels, c->w, c->h, r, gTmp, N48_DCUR_MAX, &w, &h)) src = gTmp;
        else { w = c->w; h = c->h; }
        for (uint32_t i = 0; i < 16384u; i++) gImg[i] = 0;
        for (uint32_t y = 0; y < h; y++) for (uint32_t x = 0; x < w; x++) gImg[y * 128u + x] = src[y * w + x];
        gW = w; gH = h; gHaveImage = 1; gVisible = c->visible ? 1u : 0u;
        if (pipe && gMc && !gTest) (void)apply_image(); else { gPendingImage = 1; gDeferred++; }
        break;
    }
    case N48_DCUR_STATE:
        gStates++;
        gX = rdna4cursor::scaling(r) ? rdna4cursor::position(c->x, r) : c->x;
        gY = rdna4cursor::scaling(r) ? rdna4cursor::position(c->y, r) : c->y;
        gVisible = c->visible ? 1u : 0u;
        if (!pipe || !gMc || gTest) { gDeferred++; break; }
        if (gPendingImage && gHaveImage) (void)apply_image();
        else if (!program_state() && ++gFaults <= 3u) N48LOG("d2 cursor: position write FAILED");
        check(::now_ns());
        if (gStates == 2000u || gStates == 200000u) dp2CursorTraceLocked("states");
        break;
    default: rc = -1;
    }
    IOLockUnlock(gLock);
    if (rc == 0) vrr_frame(1u);   // A cursor step on a still desktop ends the stretched blank of a variable range too
    return rc;
}
void dp2CursorTrace(const char *when) { dp2CursorTraceLocked(when); }

// Selector 36. A 64x64 green square (white rim) at the middle of the second display, then whatever macOS asked for again.
static int dp2CursorTest(bool on) {
    using namespace d2cur;
    if (!gLock) return -1;
    IOLockLock(gLock);
    int rc = -1;
    if (on && !gTest && pipe_ok() && gMc) {
        for (uint32_t i = 0; i < 16384u; i++) gTestImg[i] = 0;
        for (uint32_t y = 0; y < 64u; y++) for (uint32_t x = 0; x < 64u; x++) gTestImg[y * 128u + x] = (x < 4u || x >= 60u || y < 4u || y >= 60u) ? 0xffffffffu : 0xff00ff00u;
        const uint32_t s = gSlot == 0u ? 1u : 0u;
        { Locked l; (void)cm_fix_pipe(1); }   // 0.1.135
        if (amdgpu::n1c_d2cur_upload(s, gTestImg)) {
            const uint64_t mc = slot_mc(s);
            const uint32_t x = gD1Geom.surf.w > 64u ? (gD1Geom.surf.w - 64u) / 2u : 0u, y = gD1Geom.surf.h > 64u ? (gD1Geom.surf.h - 64u) / 2u : 0u;
            bool ok;
            {
                Locked l;
                ok = wr(kAddrHi, (uint32_t)(mc >> 32) & 0xffffu) && wr(kAddr, (uint32_t)mc) && upd(kSize, 0x01ff01ffu, (64u << 16) | 64u) &&
                     upd(kSet, 0x3ffu, 0x300u) && upd(kMall, 4u, 0u) && upd(kHot, 0x00ff00ffu, 0u) &&
                     upd(kPos, 0x3fffffffu, (y & 0x7fffu) | (x << 15)) && upd(kDst, 0x3fffu, (uint32_t)((uint64_t)x * 100000u / kPixKhz)) &&
                     upd(kCtl, 0x1f131715u, ctl_base(64u) | 1u) && wr(kFpG, kFpOne) && wr(kFpRB, kFpOne) && upd(kMat, 3u, 0u) && upd(kCm, 0xffu, kCmBase | 1u);
            }
            gTest = 1; gSlot = s; gHwVisible = 1;
            rc = ok ? 0 : -2;
            N48LOG("d2 cursor TEST: square at %u,%u in slot %u: %s; ctl %08x addr %04x:%08x size %08x pos %08x settings %08x cm %08x fp %08x/%08x mall %08x",
                   x, y, s, ok ? "programmed" : "FAILED", rd(kCtl), rd(kAddrHi) & 0xffffu, rd(kAddr), rd(kSize), rd(kPos), rd(kSet), rd(kCm), rd(kFpG), rd(kFpRB), rd(kMall));
        }
    } else if (!on && gTest) {
        gTest = 0;
        if (gHaveImage && pipe_ok()) rc = apply_image() ? 0 : -2;      // macOS's image into the other slot, its position and visibility
        else { Locked l; rc = upd(kCtl, 1u, 0u) && upd(kCm, 1u, 0u) ? 0 : -2; gHwVisible = 0; }
        N48LOG("d2 cursor TEST: back to macOS's cursor (%s); ctl %08x cm %08x pos %08x", rc ? "FAILED" : "ok", rd(kCtl), rd(kCm), rd(kPos));
    }
    IOLockUnlock(gLock);
    return rc;
}
void cursorCmFixMain() {
    if (d2cur::gCmOff || !gDcn.dev || !gScan.lock) return;
    IOLockLock(gScan.lock); (void)d2cur::cm_fix_pipe(0); (void)d2cur::cm_fix_pipe(3); IOLockUnlock(gScan.lock);
}
// The rate rounds compare the 4K front end with the GOP profile before they pause anything (CM0/CM3 CM_CONTROL expected
// 0x00000001: preflight row 18, pair rows) and write CM_BYPASS = 1 themselves (stage 6). With 0.1.135 / RDNA4FB 0.0.52 the bypass was
// already cleared and the boot's 160 Hz round was refused (6 Dec 2026 14:13). From the start of a rate operation until it returns nobody
// clears it (this driver: the counter; RDNA4FB 0.0.54: IORegistry Navi48,CursorCmHold), and a bypass that was cleared under an identity CM
// is put back first. The pointer on the 4K is hidden for that time; the engine (live) or RDNA4FB (60 Hz) clears it again afterwards.
static void cm_hold_prop(uint32_t v) { if (IOService *s = ::navi48_bringup_service()) s->setProperty("Navi48,CursorCmHold", (unsigned long long)v, 32); }
void cursorCmRoundBegin() {
    using namespace d2cur;
    if (__atomic_add_fetch(&gCmRoundHold, 1u, __ATOMIC_ACQ_REL) != 1u) return;
    cm_hold_prop(1);
    if (!gDcn.dev) return;
    const unsigned pipes[2] = { dpprod::second() ? 1u : 0u, 3u };   // 4d: the second display's engine runs pipes 1 + 3 (its profile compares their CM_CONTROL)
    for (unsigned p : pipes) {
        if (mpcc_top(p) == 0xfu) continue;
        const uint32_t b = 0xd67u + p * 0x16bu, ctl = rd(b);
        if (ctl == 0xffffffffu || (ctl & 1u)) continue;
        if (rd(b + 0x1u) || rd(b + 0xeu) || rd(b + 0xfu) || rd(b + 0x10u) || rd(b + 0x5eu) || (rd(b + 0x5au) & 0x7ffffu) != 0x1f000u) continue;
        const uint32_t want = (ctl & ~0x100u) | 1u;
        const uint64_t a = (uint64_t)gDcn.seg[2] + b;
        if (a >= gDcn.dev->rmmioSize / 4 || !dcn41_allow_write(&gDcn.allow, (uint32_t)a, want, "cmround")) continue;
        amdgpu::WREG32(*gDcn.dev, (uint32_t)a, want);
        uint32_t back = rd(b), ms = 0;
        while (back != want && ms < 60u) { IOSleep(1); ++ms; back = rd(b); }
        if (++gCmRestores <= 12u) N48LOG("cursor: CM_BYPASS put back on pipe %u for a rate operation (CM_CONTROL %08x -> %08x after %u ms)%s", p, ctl, back, ms, back == want ? "" : ": NOT latched");
    }
}
void cursorCmRoundEnd() {
    if (__atomic_sub_fetch(&d2cur::gCmRoundHold, 1u, __ATOMIC_ACQ_REL) == 0u) cm_hold_prop(0);
}
void cursorCmSetOff(bool off) { d2cur::gCmOff = off ? 1u : 0u; if (off) N48LOG("cursor: CM_BYPASS fix OFF (NVRAM navi48-nocmfix=1)"); }
void cursorTest(uint32_t op, uint32_t seconds, uint64_t out[2]) {
    if (op == 0) { gDpCursor.trace("selector 36"); dp2CursorTrace("selector 36"); out[0] = gDpCursor.active; out[1] = d2cur::gTest; return; }
    cursorCmFixMain();   // 0.1.135
    const bool main = gDpCursor.testStart((uint64_t)seconds * 1000u);
    const int d2 = dp2CursorTest(true);
    N48LOG("cursor TEST: %u s: 4K square (engine) %s, second display square %s", seconds, main ? "started" : "NOT started (engine not active)", d2 == 0 ? "on" : "NOT on");
    IOSleep(seconds * 1000u + 100u);
    gDpCursor.trace("selector 36 after");
    if (d2 != -1) (void)dp2CursorTest(false);
    dp2CursorTrace("selector 36 after");
    out[0] = main ? 1u : 0u; out[1] = (uint64_t)(int64_t)d2;
}
void dp2CursorTraceLocked(const char *when) {
    using namespace d2cur;
    N48LOG("d2 cursor [%s]: off %u storage %#llx slot %u image %ux%u (pending %u) visible %u/%u at %d,%d; images %u states %u deferred %u repairs %u reuploads %u faults %u; ctl %08x cm %08x pos %08x; paired %u right %u (pos %08x) changes %u",
           when, gOff, (unsigned long long)gMc, gSlot, gW, gH, gPendingImage, gVisible, gHwVisible, gX, gY, gImages, gStates, gDeferred, gRepairs, gReuploads, gFaults,
           gDcn.dev ? rd(kCtl) : 0u, gDcn.dev ? rd(kCm) : 0u, gDcn.dev ? rd(kPos) : 0u, gHwPaired, gHwVis3,
           gDcn.dev && gHwPaired ? rd(n48d2c::regs(3u).pos) : 0u, gPairChanges);
}
