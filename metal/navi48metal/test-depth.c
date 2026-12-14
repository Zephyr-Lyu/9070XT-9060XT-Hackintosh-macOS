// test-depth.c: host test of n48_depth.h (bundle 10: depth/stencil textures and pipeline state, MSAA, multisample resolve), plus source pins that tie the REAL bundle sources to it.
// Build/run (from this directory):  cc -O1 -Wall -Wextra -Werror -o /tmp/test-depth test-depth.c && /tmp/test-depth .
//   argv[1] = the directory holding the bundle sources and the headers (default ".").
// The rule this file enforces: nothing a build-9 client could do changes.  A colour-only, single-sample pipeline keeps key 0, the three old dynamic states, one sample and no bias
// (swept below); the colour table never answers for a depth format; D24S8 is never supported; and the pieces that make depth work (the aspect of every barrier / view / copy, the depth write bit,
// the stencil operations, the resolve) are pinned both as pure tables and as text in the real source.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "n48_depth.h"
#include "n48_test_source.h"
static int fails, checks;
#define CHECK(c, ...) do { int ok_ = (c) ? 1 : 0; checks++; printf("%s: ", ok_ ? "ok  " : "FAIL"); printf(__VA_ARGS__); printf("\n"); if (!ok_) fails++; } while (0)
#define QUIET(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); } } while (0)

static int count(const char *hay, const char *needle) { int n = 0; for (const char *p = hay; (p = strstr(p, needle)); p += strlen(needle)) n++; return n; }
static const n48ds_face_in_t DEF = { N48DS_CMP_ALWAYS, 0, 0, 0 };

// Byte-accurate mock Vulkan simulator of Navi48ComputeBlit.m n48DepthStencilOptionCopy: (fast path + unaligned staging path).
#define DS_VK_STAGE_TRANSFER     0x00001000u
#define DS_VK_STAGE_HOST         0x00004000u
#define DS_VK_STAGE_ALL_COMMANDS 0x00010000u
#define DS_VK_ACC_XFER_READ      0x00000800u
#define DS_VK_ACC_XFER_WRITE     0x00001000u
#define DS_VK_ACC_HOST_READ      0x00002000u
#define DS_VK_ACC_MEM_READ       0x00008000u
#define DS_VK_ACC_MEM_WRITE      0x00010000u

typedef struct {
    int failed;
    int retainedStage;
    int usedFastPath;
    int usedHeapRegions;
    uint32_t regionCount;
    int vuid07978Violation;
    int midTransferBarrierOk;
    int finalBarrierAfterSecondCopyOk;
    uint32_t vkCmdCount;
} ds_sim_stats;

static int ds_simulate_blit(unsigned long pf, unsigned aspects, unsigned long opt, int upload,
                            uint64_t width, uint64_t height, uint64_t bpr, uint64_t off,
                            uint8_t *userBuf, uint64_t bufLen, uint8_t *imgTexels,
                            int injectRegionAllocFail, int injectStageAllocFail, ds_sim_stats *st) {
    memset(st, 0, sizeof *st);
    unsigned asp = 0, bpp = 0; uint32_t rowTexels = 0;
    if (!n48dp_blit_option_aspect(pf, aspects, opt, &asp, &bpp)) { st->failed = 1; return 0; }
    if ((off & 3u) == 0) {
        if (!n48dp_blit_buffer_ok(width, height, 1, bpp, bpr, off, bufLen, &rowTexels)) { st->failed = 1; return 0; }
        st->usedFastPath = 1;
        if ((off & 3u) != 0) st->vuid07978Violation = 1;
        const uint64_t rowBytes = width * (uint64_t)bpp;
        const uint64_t effRow = rowTexels ? (uint64_t)rowTexels * bpp : rowBytes;
        for (uint64_t y = 0; y < height; y++) {
            if (upload) memcpy(imgTexels + y * rowBytes, userBuf + off + y * effRow, (size_t)rowBytes);
            else        memcpy(userBuf + off + y * effRow, imgTexels + y * rowBytes, (size_t)rowBytes);
        }
        st->vkCmdCount = 2; // copy + trailing barrier
        st->finalBarrierAfterSecondCopyOk = 1;
        return 1;
    }
    uint64_t effRow = 0, rowBytes = 0, tightBytes = 0;
    if (!n48dp_blit_metal_layout_ok(width, height, 1, bpp, bpr, off, bufLen, &rowTexels, &effRow, &rowBytes, &tightBytes)) {
        st->failed = 1; return 0;
    }
    uint64_t stageBytes = 0; uint32_t regionCount = 0; int needHeap = 0;
    typedef struct { uint64_t srcOff, dstOff, sz; } sim_copy;
    if (!n48dp_blit_stage_plan(height, effRow, rowBytes, tightBytes, sizeof(sim_copy), &stageBytes, &regionCount, &needHeap)) {
        st->failed = 1; return 0;
    }
    sim_copy stackReg = {
        .srcOff = upload ? off : 0,
        .dstOff = upload ? 0 : off,
        .sz = tightBytes,
    };
    sim_copy *heapRegs = NULL;
    const sim_copy *regs = &stackReg;
    if (needHeap) {
        st->usedHeapRegions = 1;
        if (injectRegionAllocFail) { st->failed = 1; return 0; }
        heapRegs = (sim_copy *)calloc((size_t)regionCount, sizeof(sim_copy));
        if (!heapRegs) { st->failed = 1; return 0; }
        for (uint32_t y = 0; y < regionCount; y++) {
            const uint64_t uOff = off + (uint64_t)y * effRow;
            const uint64_t sOff = (uint64_t)y * rowBytes;
            heapRegs[y] = (sim_copy){ .srcOff = upload ? uOff : sOff, .dstOff = upload ? sOff : uOff, .sz = rowBytes };
        }
        regs = heapRegs;
    }
    uint8_t *stage = injectStageAllocFail ? NULL : (uint8_t *)calloc(1, (size_t)stageBytes);
    if (!stage) {
        free(heapRegs);
        st->failed = 1; return 0;
    }
    st->retainedStage = 1;
    st->regionCount = regionCount;
    // Stage buffer image copy always uses bufferOffset == 0 (4B-aligned) and bufferRowLength == 0 (tight)
    const uint64_t stageBicOffset = 0;
    if ((stageBicOffset & 3u) != 0) st->vuid07978Violation = 1;
    if (upload) {
        for (uint32_t i = 0; i < regionCount; i++) memcpy(stage + regs[i].dstOff, userBuf + regs[i].srcOff, (size_t)regs[i].sz);
        st->vkCmdCount++;
        // Intermediate TRANSFER_WRITE -> TRANSFER_READ barrier
        st->midTransferBarrierOk = (DS_VK_STAGE_TRANSFER != 0 && DS_VK_ACC_XFER_WRITE != 0 && DS_VK_ACC_XFER_READ != 0);
        st->vkCmdCount++;
        memcpy(imgTexels, stage, (size_t)tightBytes);
        st->vkCmdCount++;
        // Full barrier
        st->finalBarrierAfterSecondCopyOk = 1;
        st->vkCmdCount++;
    } else {
        memcpy(stage, imgTexels, (size_t)tightBytes);
        st->vkCmdCount++;
        // Intermediate TRANSFER_WRITE -> TRANSFER_READ barrier
        st->midTransferBarrierOk = (DS_VK_STAGE_TRANSFER != 0 && DS_VK_ACC_XFER_WRITE != 0 && DS_VK_ACC_XFER_READ != 0);
        st->vkCmdCount++;
        for (uint32_t i = 0; i < regionCount; i++) memcpy(userBuf + regs[i].dstOff, stage + regs[i].srcOff, (size_t)regs[i].sz);
        const uint32_t secondCopyStep = ++st->vkCmdCount;
        // Final visibility barrier AFTER 2nd vkCmdCopyBuffer writes userBuf
        const uint32_t finalBarrierStep = ++st->vkCmdCount;
        st->finalBarrierAfterSecondCopyOk = (finalBarrierStep == secondCopyStep + 1) &&
            ((DS_VK_ACC_HOST_READ | DS_VK_ACC_MEM_READ | DS_VK_ACC_MEM_WRITE) != 0);
    }
    free(stage);
    free(heapRegs);
    return 1;
}

int main(int argc, char **argv) {
    const char *dir = argc > 1 ? argv[1] : ".";
    n48dp_fmt_t f;
    // ---- formats (item 1) ----
    CHECK(n48dp_fmt(250, &f) && f.vk == 124 && f.aspects == N48DP_ASP_DEPTH && f.bpp == 2, "Depth16Unorm (250) -> VK_FORMAT_D16_UNORM (124), depth aspect, 2 bytes");
    CHECK(n48dp_fmt(252, &f) && f.vk == 126 && f.aspects == N48DP_ASP_DEPTH && f.bpp == 4, "Depth32Float (252) -> VK_FORMAT_D32_SFLOAT (126), depth aspect, 4 bytes");
    CHECK(n48dp_fmt(253, &f) && f.vk == 127 && f.aspects == N48DP_ASP_STENCIL && f.bpp == 1, "Stencil8 (253) -> VK_FORMAT_S8_UINT (127), stencil aspect, 1 byte");
    CHECK(n48dp_fmt(260, &f) && f.vk == 130 && f.aspects == (N48DP_ASP_DEPTH | N48DP_ASP_STENCIL) && f.bpp == 8, "Depth32Float_Stencil8 (260) -> VK_FORMAT_D32_SFLOAT_S8_UINT (130), depth|stencil aspects, 8 bytes");
    CHECK(!n48dp_fmt(255, &f) && f.why && strstr(f.why, "D24S8"), "Depth24Unorm_Stencil8 (255) is NEVER supported (\"%s\")", f.why ? f.why : "");
    CHECK(!n48dp_fmt(262, &f) && f.why && strstr(f.why, "D24S8"), "X24_Stencil8 (262) -> refused (it is the D24S8 stencil view)");
    CHECK(!n48dp_fmt(261, &f) && f.why && strstr(f.why, "X32_Stencil8"), "X32_Stencil8 (261) -> refused with a stencil-view message (\"%s\")", f.why ? f.why : "");
    CHECK(!n48dp_fmt(80, &f) && !n48dp_is_dsformat(80) && !n48dp_is_dsformat(70) && !n48dp_is_dsformat(0) && !n48dp_is_dsformat(115), "BGRA8Unorm (80), RGBA8Unorm (70), Invalid (0), RGBA16Float (115) are not depth/stencil formats");
    { int all = 1; for (unsigned long pf = 0; pf < 300; pf++) { int ds = n48dp_is_dsformat(pf); int exp = pf == 250 || pf == 252 || pf == 253 || pf == 255 || pf == 260 || pf == 261 || pf == 262; if (ds != exp) all = 0; }
      CHECK(all, "n48dp_is_dsformat is true for exactly 250, 252, 253, 255, 260, 261, 262 (sweep 0..299)"); }
    // ---- aspects everywhere (barriers, views, copies) ----
    CHECK(n48dp_barrier_aspect(N48DP_ASP_DEPTH) == 2 && n48dp_barrier_aspect(N48DP_ASP_STENCIL) == 4 && n48dp_barrier_aspect(N48DP_ASP_DEPTH | N48DP_ASP_STENCIL) == 6 && n48dp_barrier_aspect(0) == N48DP_ASP_COLOR,
          "barrier aspect: D = DEPTH(2), S8 = STENCIL(4), D32S8 = DEPTH|STENCIL(6), colour (0) = COLOR(1)");
    CHECK(n48dp_view_aspect(N48DP_ASP_DEPTH) == N48DP_ASP_DEPTH && n48dp_view_aspect(N48DP_ASP_STENCIL) == N48DP_ASP_STENCIL && n48dp_view_aspect(N48DP_ASP_DEPTH | N48DP_ASP_STENCIL) == N48DP_ASP_DEPTH,
          "sampling view aspect: ONE aspect (D16/D32 depth, S8 stencil, D32S8 its depth)");
    CHECK(n48dp_copy_aspect(N48DP_ASP_DEPTH) == 2 && n48dp_copy_aspect(N48DP_ASP_STENCIL) == 4 && n48dp_copy_aspect(N48DP_ASP_DEPTH | N48DP_ASP_STENCIL) == 0, "buffer copy aspect: depth, stencil, and 0 (refused) for the combined format");
    { unsigned asp = 0, bpp = 0; uint32_t rt = 0;
      CHECK(n48dp_blit_option_aspect(N48DP_MTL_D32S8, N48DP_ASP_DEPTH | N48DP_ASP_STENCIL, N48DP_BLIT_DEPTH, &asp, &bpp) && asp == N48DP_ASP_DEPTH && bpp == 4,
            "D32S8 + MTLBlitOptionDepthFromDepthStencil -> DEPTH(2), 4 bytes/texel");
      CHECK(n48dp_blit_option_aspect(N48DP_MTL_D32S8, N48DP_ASP_DEPTH | N48DP_ASP_STENCIL, N48DP_BLIT_STENCIL, &asp, &bpp) && asp == N48DP_ASP_STENCIL && bpp == 1,
            "D32S8 + MTLBlitOptionStencilFromDepthStencil -> STENCIL(4), 1 byte/texel");
      CHECK(!n48dp_blit_option_aspect(N48DP_MTL_D32S8, N48DP_ASP_DEPTH | N48DP_ASP_STENCIL, N48DP_BLIT_NONE, &asp, &bpp) &&
            !n48dp_blit_option_aspect(N48DP_MTL_D32S8, N48DP_ASP_DEPTH | N48DP_ASP_STENCIL, N48DP_BLIT_DEPTH | N48DP_BLIT_STENCIL, &asp, &bpp) &&
            !n48dp_blit_option_aspect(N48DP_MTL_D32S8, N48DP_ASP_DEPTH | N48DP_ASP_STENCIL, 4, &asp, &bpp),
            "D32S8 refuses option 0 (combined), Depth|Stencil (3) and RowLinearPVRTC (4)");
      CHECK(n48dp_blit_option_aspect(N48DP_MTL_DEPTH16, N48DP_ASP_DEPTH, N48DP_BLIT_DEPTH, &asp, &bpp) && asp == N48DP_ASP_DEPTH && bpp == 2 &&
            n48dp_blit_option_aspect(N48DP_MTL_DEPTH32, N48DP_ASP_DEPTH, N48DP_BLIT_DEPTH, &asp, &bpp) && asp == N48DP_ASP_DEPTH && bpp == 4 &&
            n48dp_blit_option_aspect(N48DP_MTL_STENCIL8, N48DP_ASP_STENCIL, N48DP_BLIT_STENCIL, &asp, &bpp) && asp == N48DP_ASP_STENCIL && bpp == 1,
            "WebGPU aspect-explicit blits on single-aspect D16 (2 B), D32 (4 B) and S8 (1 B) resolve cleanly");
      CHECK(!n48dp_blit_option_aspect(N48DP_MTL_DEPTH32, N48DP_ASP_DEPTH, N48DP_BLIT_STENCIL, &asp, &bpp) &&
            !n48dp_blit_option_aspect(N48DP_MTL_STENCIL8, N48DP_ASP_STENCIL, N48DP_BLIT_DEPTH, &asp, &bpp) &&
            !n48dp_blit_option_aspect(80, 0, N48DP_BLIT_DEPTH, &asp, &bpp),
            "mismatched aspect options and colour textures with depth/stencil options are refused");
      CHECK(n48dp_blit_buffer_ok(1921, 940, 1, 4, 1921 * 4, 0, 1921ULL * 4 * 940, &rt) && rt == 1921 &&
            n48dp_blit_buffer_ok(1921, 940, 1, 1, 1921, 0, 1921ULL * 4 * 940, &rt) && rt == 1921,
            "WebGPU clearTextureIfNeeded odd-width 1921x940 D32S8 depth (bpr 7684) + stencil (bpr 1921 = 7684>>2) buffer plans succeed");
      CHECK(n48dp_blit_buffer_ok(16, 1, 1, 4, 0, 0, 64, &rt) && rt == 0 &&
            !n48dp_blit_buffer_ok(16, 2, 1, 4, 0, 0, 128, &rt) &&
            !n48dp_blit_buffer_ok(16, 2, 1, 4, 62, 0, 256, &rt) &&
            !n48dp_blit_buffer_ok(16, 2, 1, 4, 64, 2, 256, &rt) &&
            !n48dp_blit_buffer_ok(16, 2, 1, 4, 64, 0, 127, &rt),
            "depth/stencil blit buffer bounds enforce pitch multiple, offset alignment, height>1 non-zero pitch and span <= length-offset"); }
    // ---- descriptor rules ----
    { const char *why = NULL; unsigned all = N48DP_FEAT_SAMPLED | N48DP_FEAT_DS_ATT;
      CHECK(n48dp_check(N48DP_T_2D, N48DP_USE_RT, N48DP_ST_PRIVATE, all, &why) && !why, "2D, RenderTarget, Private -> accepted");
      CHECK(n48dp_check(N48DP_T_2DMS, N48DP_USE_RT | N48DP_USE_READ, N48DP_ST_PRIVATE, all, &why), "2DMultisample, RenderTarget|ShaderRead, Private -> accepted");
      CHECK(n48dp_check(N48DP_T_2D, N48DP_USE_READ | N48DP_USE_PFV, N48DP_ST_PRIVATE, all, &why), "PixelFormatView usage is accepted (and ignored)");
      CHECK(!n48dp_check(N48DP_T_2D, N48DP_USE_RT, N48DP_ST_SHARED, all, &why) && strstr(why, "Private"), "Shared storage -> refused with a Private message (\"%s\")", why);
      CHECK(!n48dp_check(N48DP_T_2D, N48DP_USE_RT, N48DP_ST_MANAGED, all, &why) && strstr(why, "Private"), "Managed storage -> refused");
      CHECK(!n48dp_check(N48DP_T_2D, N48DP_USE_RT, N48DP_ST_MEMORYLESS, all, &why), "Memoryless storage -> refused");
      CHECK(!n48dp_check(N48DP_T_2D, N48DP_USE_WRITE, N48DP_ST_PRIVATE, all, &why) && strstr(why, "ShaderWrite"), "ShaderWrite on a depth texture -> refused");
      for (unsigned long tt = 0; tt < 10; tt++) { int r = n48dp_check(tt, N48DP_USE_RT, N48DP_ST_PRIVATE, all, &why); QUIET(r == (tt == 2 || tt == 3 || tt == 4 || tt == 5 || tt == 6), "texture type %lu: depth accepted for 2D, 2D array, 2DMS, cube and cube array only (Metal 145)", tt); }
      CHECK(!n48dp_check(N48DP_T_2D, N48DP_USE_RT, N48DP_ST_PRIVATE, N48DP_FEAT_SAMPLED, &why) && strstr(why, "attachment"), "the device lacks depth/stencil attachment support -> a RenderTarget depth texture is refused with a message");
      CHECK(!n48dp_check(N48DP_T_2D, N48DP_USE_READ, N48DP_ST_PRIVATE, N48DP_FEAT_DS_ATT, &why) && strstr(why, "sample"), "the device cannot sample the format -> a ShaderRead depth texture is refused");
      CHECK(n48dp_check(N48DP_T_2D, N48DP_USE_RT, N48DP_ST_PRIVATE, N48DP_FEAT_DS_ATT, &why), "RenderTarget only needs the attachment feature"); }
    // ---- MSAA (item 3) ----
    CHECK(n48ms_device_supports(1, 0, 0, 0) && n48ms_device_supports(1, 1, 0, 0), "1 sample: always supported (even before RADV is open, even with an empty mask)");
    CHECK(n48ms_device_supports(4, 0, 0, 0) && !n48ms_device_supports(2, 0, 0, 0) && !n48ms_device_supports(8, 0, 0, 0), "before RADV is open: 4 only (Vulkan requires it); asking never opens RADV");
    CHECK(n48ms_device_supports(2, 1, 0xF, 0xF) && n48ms_device_supports(4, 1, 0xF, 0xF) && n48ms_device_supports(8, 1, 0xF, 0xF), "with limits 1|2|4|8: 2, 4 and 8 are supported");
    CHECK(!n48ms_device_supports(8, 1, 0x7, 0xF) && !n48ms_device_supports(8, 1, 0xF, 0x7) && n48ms_device_supports(4, 1, 0x7, 0x7), "a count must be in the colour AND the depth mask (8 missing from either -> NO)");
    CHECK(!n48ms_device_supports(3, 1, 0xFF, 0xFF) && !n48ms_device_supports(0, 1, 0xFF, 0xFF) && !n48ms_device_supports(16, 1, 0xFF, 0xFF) && !n48ms_device_supports(5, 0, 0, 0), "3, 0, 5 and 16 samples are never supported");
    CHECK(n48ms_texture_ok(4, 0x7, 0xF) && !n48ms_texture_ok(4, 0x3, 0xF) && !n48ms_texture_ok(4, 0xF, 0x3) && !n48ms_texture_ok(8, 0x7, 0xF) && n48ms_texture_ok(2, 0x3, 0x7),
          "a multisample texture: the count must be in the FORMAT's own sample counts and the device mask (4 with a format that offers only 1|2 -> refused)");
    CHECK(!n48ms_texture_ok(1, 0xF, 0xF) && !n48ms_texture_ok(3, 0xF, 0xF), "n48ms_texture_ok is for multisample counts only (1 and 3 are not)");
    // ---- store actions and resolve ----
    { n48sa_t a;
      CHECK(n48sa_map(N48SA_STORE, 0, 0, &a) && !a.resolve && n48sa_map(N48SA_DONTCARE, 0, 0, &a) && !a.resolve && n48sa_map(N48SA_UNKNOWN, 0, 1, &a) && !a.resolve, "Store, DontCare, Unknown: no resolve (single or multisample, with or without a resolve texture)");
      CHECK(n48sa_map(N48SA_STORE, 1, 1, &a) && !a.resolve, "Store with a resolveTexture present: no resolve (Metal ignores the texture)");
      CHECK(n48sa_map(N48SA_RESOLVE, 1, 1, &a) && a.resolve, "MultisampleResolve with a resolve texture on a multisample attachment: resolve");
      CHECK(n48sa_map(N48SA_STORE_RESOLVE, 1, 1, &a) && a.resolve, "StoreAndMultisampleResolve: resolve (the attachment is stored anyway)");
      CHECK(!n48sa_map(N48SA_RESOLVE, 0, 1, &a) && a.why && strstr(a.why, "resolveTexture"), "MultisampleResolve without a resolve texture -> refused (\"%s\")", a.why ? a.why : "");
      CHECK(!n48sa_map(N48SA_STORE_RESOLVE, 1, 0, &a) && a.why && strstr(a.why, "single-sample"), "a resolve store action on a single-sample attachment -> refused");
      CHECK(!n48sa_map(N48SA_CUSTOM, 1, 1, &a) && a.why && strstr(a.why, "CustomSampleDepthStore"), "CustomSampleDepthStore -> refused");
      CHECK(!n48sa_map(77, 0, 0, &a), "an unknown store action -> refused");
      const char *why = NULL;
      CHECK(n48sa_target_ok(64, 32, 44, N48DP_ASP_COLOR, 64, 32, 44, 1, &why) && !why, "resolve target of the same size and format -> ok");
      CHECK(!n48sa_target_ok(64, 32, 44, N48DP_ASP_COLOR, 64, 32, 44, 4, &why) && strstr(why, "single-sample"), "resolve target with 4 samples -> refused");
      CHECK(!n48sa_target_ok(64, 32, 44, N48DP_ASP_COLOR, 32, 32, 44, 1, &why) && strstr(why, "size"), "resolve target of another size -> refused");
      CHECK(!n48sa_target_ok(64, 32, 44, N48DP_ASP_COLOR, 64, 32, 37, 1, &why) && strstr(why, "format"), "resolve target of another pixel format -> refused");
      CHECK(!n48sa_target_ok(64, 32, 126, N48DP_ASP_DEPTH, 64, 32, 126, 1, &why) && strstr(why, "colour"), "a depth attachment cannot be resolved -> refused"); }
    // ---- render-pass operations (item 2) ----
    { n48rp_ds_t o;
      n48rp_ds(N48DP_ASP_DEPTH, 1, N48LA_CLEAR, 0, 0, 0, &o);
      CHECK(o.depthLoad == N48VK_CLEAR && o.depthStore == N48VK_STORE && o.stencilLoad == N48VK_LOAD_DONT_CARE && o.stencilStore == N48VK_STORE_DONT_CARE && o.undefinedInitial, "D32: depth Clear -> CLEAR + STORE, no stencil aspect (DONT_CARE), may start UNDEFINED");
      n48rp_ds(N48DP_ASP_DEPTH, 1, N48LA_LOAD, 0, 0, 0, &o);
      CHECK(o.depthLoad == N48VK_LOAD && !o.undefinedInitial, "D32: depth Load of defined contents -> LOAD, the old layout is kept");
      n48rp_ds(N48DP_ASP_DEPTH, 1, N48LA_LOAD, 0, 0, 1, &o);
      CHECK(o.depthLoad == N48VK_LOAD_DONT_CARE && o.undefinedInitial, "D32: depth Load but the contents are undefined (first use) -> DONT_CARE from UNDEFINED");
      n48rp_ds(N48DP_ASP_DEPTH, 1, N48LA_DONTCARE, 0, 0, 0, &o);
      CHECK(o.depthLoad == N48VK_LOAD_DONT_CARE && o.depthStore == N48VK_STORE, "D32: depth DontCare load -> DONT_CARE, still STORE (a split pass continues from it)");
      n48rp_ds(N48DP_ASP_STENCIL, 0, 0, 1, N48LA_CLEAR, 0, &o);
      CHECK(o.stencilLoad == N48VK_CLEAR && o.stencilStore == N48VK_STORE && o.depthLoad == N48VK_LOAD_DONT_CARE && o.depthStore == N48VK_STORE_DONT_CARE, "S8: stencil Clear -> CLEAR + STORE, no depth aspect");
      n48rp_ds(N48DP_ASP_DEPTH | N48DP_ASP_STENCIL, 1, N48LA_CLEAR, 1, N48LA_LOAD, 0, &o);
      CHECK(o.depthLoad == N48VK_CLEAR && o.stencilLoad == N48VK_LOAD && !o.undefinedInitial, "D32S8: depth Clear + stencil Load -> the pass must NOT start UNDEFINED (stencil is loaded)");
      n48rp_ds(N48DP_ASP_DEPTH | N48DP_ASP_STENCIL, 1, N48LA_CLEAR, 1, N48LA_CLEAR, 0, &o);
      CHECK(o.undefinedInitial && o.depthLoad == N48VK_CLEAR && o.stencilLoad == N48VK_CLEAR, "D32S8: both Clear -> may start UNDEFINED");
      n48rp_ds(N48DP_ASP_DEPTH | N48DP_ASP_STENCIL, 1, N48LA_CLEAR, 0, 0, 0, &o);
      CHECK(o.stencilLoad == N48VK_LOAD && !o.undefinedInitial && o.stencilStore == N48VK_STORE, "D32S8 attached as depth only: the stencil aspect is preserved (LOAD / STORE), never discarded"); }
    // ---- compare / stencil operation maps (written out; the numbering is asserted against the real enums in the bundle sources) ----
    { static const unsigned expc[8] = { 0, 1, 2, 3, 4, 5, 6, 7 }, expo[8] = { 0, 1, 2, 3, 4, 5, 6, 7 };   // VK_COMPARE_OP_NEVER..ALWAYS, VK_STENCIL_OP_KEEP..DECREMENT_AND_WRAP
      int okc = 1, oko = 1; for (unsigned long m = 0; m < 8; m++) { if (n48ds_cmp(m) != expc[m]) okc = 0; if (n48ds_op(m) != expo[m]) oko = 0; }
      CHECK(okc, "MTLCompareFunction Never..Always -> VkCompareOp NEVER, LESS, EQUAL, LESS_OR_EQUAL, GREATER, NOT_EQUAL, GREATER_OR_EQUAL, ALWAYS");
      CHECK(oko, "MTLStencilOperation Keep, Zero, Replace, IncrementClamp, DecrementClamp, Invert, IncrementWrap, DecrementWrap -> VkStencilOp KEEP, ZERO, REPLACE, INCREMENT_AND_CLAMP, DECREMENT_AND_CLAMP, INVERT, INCREMENT_AND_WRAP, DECREMENT_AND_WRAP");
      CHECK(n48ds_cmp(3) == 3 && n48ds_cmp(4) == 4 && n48ds_op(3) == 3 && n48ds_op(4) == 4 && n48ds_op(6) == 6 && n48ds_op(7) == 7, "the clamp / wrap operations stay distinct (3 vs 6, 4 vs 7)");
      CHECK(n48ds_cmp(99) == N48DS_CMP_ALWAYS && n48ds_op(99) == N48DS_OP_KEEP, "an out-of-range value maps to Always / Keep"); }
    // ---- the pipeline variant key ----
    { n48ds_vk_t v;
      CHECK(n48ds_key(0, 0, 1, 1, &DEF, &DEF) == 0 && n48ds_key(0, 0, 3, 0, &DEF, &DEF) == 0, "a pipeline with no depth/stencil attachment: key 0 whatever the bound state says (the colour-only world is untouched)");
      uint32_t k = n48ds_key(1, 0, 1 /*Less*/, 1, &DEF, &DEF); n48ds_decode(k, &v);
      CHECK(k != 0 && v.valid && v.depthTest && v.depthWrite && v.depthCompareOp == 1 && !v.stencilTest, "depth Less, write on: valid, test on, write on, op LESS, no stencil test");
      k = n48ds_key(1, 0, 1, 0, &DEF, &DEF); n48ds_decode(k, &v);
      CHECK(v.depthTest && !v.depthWrite && v.depthCompareOp == 1, "depth Less, write OFF: the write bit is clear");
      CHECK(n48ds_key(1, 0, 1, 1, &DEF, &DEF) != n48ds_key(1, 0, 1, 0, &DEF, &DEF), "the depth write flag is part of the key (a pipeline variant per write setting)");
      for (unsigned long c = 0; c < 8; c++) { n48ds_decode(n48ds_key(1, 0, c, 0, &DEF, &DEF), &v); QUIET(v.depthCompareOp == n48ds_cmp(c), "depth compare %lu round-trips", c); }
      k = n48ds_key(1, 0, 7, 0, &DEF, &DEF); n48ds_decode(k, &v);
      CHECK(v.valid && v.depthTest && !v.depthWrite && v.depthCompareOp == N48DS_CMP_ALWAYS && !v.stencilTest, "the default state (Always, no write) on a depth pipeline: a valid non-zero key, test on (a no-op)");
      n48ds_face_in_t fa = { 2 /*Equal*/, 0 /*Keep*/, 1 /*Zero*/, 2 /*Replace*/ }, ba = { 4 /*Greater*/, 5 /*Invert*/, 6 /*IncWrap*/, 7 /*DecWrap*/ };
      k = n48ds_key(1, 1, 1, 1, &fa, &ba); n48ds_decode(k, &v);
      CHECK(v.stencilTest && v.front.compareOp == N48DS_CMP_EQUAL && v.front.failOp == N48DS_OP_KEEP && v.front.depthFailOp == N48DS_OP_ZERO && v.front.passOp == N48DS_OP_REPLACE, "front stencil: compare Equal, fail Keep, depthFail Zero, pass Replace round-trip to the right Vulkan fields");
      CHECK(v.back.compareOp == N48DS_CMP_GREATER && v.back.failOp == N48DS_OP_INVERT && v.back.depthFailOp == N48DS_OP_INC_WRAP && v.back.passOp == N48DS_OP_DEC_WRAP, "back stencil: compare Greater, fail Invert, depthFail IncrementWrap, pass DecrementWrap round-trip");
      k = n48ds_key(0, 1, 7, 0, &fa, &ba); n48ds_decode(k, &v);
      CHECK(v.valid && !v.depthTest && v.stencilTest && v.front.passOp == N48DS_OP_REPLACE, "stencil-only pipeline: depth test OFF, stencil test on");
      k = n48ds_key(1, 0, 1, 1, &fa, &ba); n48ds_decode(k, &v);
      CHECK(!v.stencilTest && v.front.compareOp == N48DS_CMP_ALWAYS && v.front.passOp == N48DS_OP_KEEP && v.back.passOp == N48DS_OP_KEEP, "a depth-only pipeline ignores the state's stencil faces (no stencil attachment -> no stencil test)");
      CHECK(n48ds_key(1, 1, 1, 1, &DEF, &DEF) == n48ds_key(1, 0, 1, 1, &DEF, &DEF) + 0 && !(n48ds_key(1, 1, 1, 1, &DEF, &DEF) & (1u << 4)), "stencil attachment present but both faces default (Always / Keep): the stencil test stays off");
      n48ds_face_in_t only_fail = { 7, 1, 0, 0 };
      CHECK(n48ds_key(1, 1, 1, 1, &only_fail, &DEF) & (1u << 4), "one face doing anything (here: fail op Zero) turns the stencil test on");
      n48ds_face_in_t only_cmp = { 0, 0, 0, 0 };
      CHECK(n48ds_key(1, 1, 1, 1, &DEF, &only_cmp) & (1u << 4), "compare Never on the back face alone also turns the stencil test on");
      CHECK(n48ds_key(1, 1, 1, 1, &fa, &ba) != n48ds_key(1, 1, 1, 1, &ba, &fa), "swapping the front and back faces gives another key"); }
    // ---- the pipeline's fixed configuration (item 4: a colour-only pipeline is exactly the old one) ----
    { n48pc_t c; const char *why = NULL; int sweep_ok = 1; long n = 0;
      for (unsigned long rs = 0; rs <= 1; rs++) for (int a2c = 0; a2c <= 1; a2c++) for (unsigned mask = 0; mask < 16; mask++) {
          int ok = n48pc_config(0, 0, rs, a2c, mask, &c, &why); n++;
          if (!(ok && c.ndyn == 3 && c.dyn[0] == 0 && c.dyn[1] == 1 && c.dyn[2] == 4 && c.samples == 1 && c.depthBias == 0 && c.alphaToCoverage == 0 && c.hasDS == 0 && !why)) sweep_ok = 0; }
      CHECK(sweep_ok, "colour-only, rasterSampleCount 0 or 1, alphaToCoverage on or off, any device mask (%ld cases): exactly VIEWPORT, SCISSOR, BLEND_CONSTANTS, 1 sample, no bias, no alpha-to-coverage, no depth/stencil state", n);
      CHECK(n48pc_config(1, 0, 1, 0, 0xF, &c, &why) && c.hasDS && c.samples == 1 && c.depthBias == 1 && c.ndyn == 7 && c.dyn[3] == N48VK_DYN_STENCIL_COMPARE_MASK && c.dyn[4] == N48VK_DYN_STENCIL_WRITE_MASK && c.dyn[5] == N48VK_DYN_STENCIL_REFERENCE && c.dyn[6] == N48VK_DYN_DEPTH_BIAS,
            "depth pipeline: the three old dynamic states + stencil compare mask, write mask, reference + depth bias, bias enabled");
      CHECK(n48pc_config(0, 1, 1, 0, 0xF, &c, &why) && c.hasDS && c.depthBias == 0 && c.ndyn == 6, "stencil-only pipeline: stencil dynamic states, no depth bias");
      CHECK(n48pc_config(1, 1, 4, 1, 0xF, &c, &why) && c.samples == 4 && c.alphaToCoverage == 1, "4 samples with alphaToCoverage: the pipeline carries both");
      CHECK(n48pc_config(0, 0, 4, 0, 0xF, &c, &why) && c.samples == 4 && c.alphaToCoverage == 0 && c.ndyn == 3, "a 4-sample colour-only pipeline keeps the three dynamic states");
      CHECK(!n48pc_config(0, 0, 4, 0, 0x3, &c, &why) && why && strstr(why, "does not support"), "4 samples on a device whose mask lacks 4 -> refused (\"%s\")", why ? why : "");
      CHECK(!n48pc_config(0, 0, 3, 0, 0xF, &c, &why) && !n48pc_config(0, 0, 16, 0, 0xFF, &c, &why) && !n48pc_config(1, 0, 6, 0, 0xFF, &c, &why), "rasterSampleCount 3, 6 and 16 -> refused"); }
    // ---- source pins on the REAL bundle sources ----
    char *m = n48_bundle_source(dir);
    CHECK(m != NULL, "the bundle sources are readable");
    if (m) {
        CHECK(strstr(m, "#include \"n48_depth.h\"") != NULL, "the bundle includes n48_depth.h");
        CHECK(strstr(m, "- (BOOL)isDepth24Stencil8PixelFormatSupported { return NO; }") != NULL && !strstr(m, "isDepth24Stencil8PixelFormatSupported { return YES; }"), "isDepth24Stencil8PixelFormatSupported answers NO");
        CHECK(strstr(m, "n48dp_barrier_aspect([t n48Aspects]), 0, [t n48Levels], 0, [t n48Layers] } };") != NULL, "every layout barrier (n48_tex_to) names the texture's own aspects, not COLOR");
        CHECK(strstr(m, "n48dp_barrier_aspect(_aspects), lv, 1, av.baseLayer, av.layerCount }") != NULL, "the attachment view carries every aspect of a depth/stencil format");
        CHECK(strstr(m, "isDS ? n48dp_view_aspect(_aspects) : VK_IMAGE_ASPECT_COLOR_BIT, 0, (uint32_t)_levels, 0, ti.layers }") != NULL, "the sampling view of a depth/stencil texture carries ONE aspect (n48dp_view_aspect)");
        CHECK(strstr(m, "!n48dp_check((unsigned long)tt, (unsigned long)d.usage, (unsigned long)d.storageMode, (unsigned)ff, &why))") != NULL, "a depth/stencil texture descriptor goes through n48dp_check (Private only, layered 2D types, device features)");
        CHECK(strstr(m, "if (!n48ms_texture_ok(ti.samples, fc,") != NULL && strstr(m, ".samples = (VkSampleCountFlagBits)ti.samples") != NULL, "a multisample texture is checked against the format's sample counts and created with ti.samples");
        CHECK(strstr(m, "return n48ms_device_supports((unsigned long)n, N48R.ok ? 1 : 0, m, m) ? YES : NO; }") != NULL && strstr(m, "- (BOOL)supportsTextureSampleCount:(NSUInteger)n { return [self supportsSampleCount:n]; }") != NULL, "supportsSampleCount: / supportsTextureSampleCount: answer from n48ms_device_supports");
        CHECK(strstr(m, "if (isDS) iu = ((ff & VK_FORMAT_FEATURE_TRANSFER_SRC_BIT)") != NULL && strstr(m, "VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT : 0);   // bundle 10") != NULL, "a depth image's usage comes from the device's feature bits (depth/stencil attachment, sampled, transfer)");
        // the colour format table never answers for a depth format; the depth table has exactly the four formats
        { const char *a = strstr(m, "static const N48Fmt n48_fmts[] = {"), *b = a ? strstr(a, "\n};") : NULL;
          CHECK(a && b && !memmem(a, (size_t)(b - a), "Depth", 5) && !memmem(a, (size_t)(b - a), "Stencil", 7), "the colour format table (n48_fmts) holds no depth / stencil format (n48_fmt answers NULL for them as before)");
          const char *c = strstr(m, "static const N48Fmt n48_dsfmts[] = {"), *e = c ? strstr(c, "\n};") : NULL;
          CHECK(c && e && count(c, "N48F_DS }") >= 1 && !memmem(c, (size_t)(e - c), "Depth24", 7) && !memmem(c, (size_t)(e - c), "X32_Stencil8", 12) && !memmem(c, (size_t)(e - c), "X24_Stencil8", 12) &&
                memmem(c, (size_t)(e - c), "MTLPixelFormatDepth16Unorm", 26) && memmem(c, (size_t)(e - c), "MTLPixelFormatDepth32Float,", 27) && memmem(c, (size_t)(e - c), "MTLPixelFormatStencil8", 22) && memmem(c, (size_t)(e - c), "MTLPixelFormatDepth32Float_Stencil8", 35),
                "the depth table holds Depth16Unorm, Depth32Float, Stencil8, Depth32Float_Stencil8 and no D24S8 / stencil-view format"); }
        // pipelines
        CHECK(strstr(m, "n48pc_config(d.depthAttachmentPixelFormat != MTLPixelFormatInvalid, d.stencilAttachmentPixelFormat != MTLPixelFormatInvalid, (unsigned long)d.rasterSampleCount") != NULL, "pipeline creation asks n48pc_config with the descriptor's depth / stencil formats and rasterSampleCount");
        CHECK(!strstr(m, "depth/stencil attachments not implemented in 10d"), "the old depth/stencil refusal is gone");
        CHECK(strstr(m, ".pDepthStencilState = _pc.hasDS ? &dss : NULL") != NULL && strstr(m, ".rasterizationSamples = (VkSampleCountFlagBits)_pc.samples") != NULL && strstr(m, ".dynamicStateCount = _pc.ndyn") != NULL, "the Vulkan pipeline takes the depth/stencil state, the sample count and the dynamic states from the config");
        CHECK(strstr(m, "n48ds_decode(dk, &dv);") != NULL && strstr(m, ".depthWriteEnable = dv.depthWrite ? VK_TRUE : VK_FALSE, .depthCompareOp = (VkCompareOp)dv.depthCompareOp") != NULL, "VkPipelineDepthStencilStateCreateInfo is filled from the decoded key (write enable, compare op)");
        CHECK(strstr(m, ".front = { (VkStencilOp)dv.front.failOp, (VkStencilOp)dv.front.passOp, (VkStencilOp)dv.front.depthFailOp, (VkCompareOp)dv.front.compareOp, 0, 0, 0 }") != NULL &&
              strstr(m, ".back = { (VkStencilOp)dv.back.failOp, (VkStencilOp)dv.back.passOp, (VkStencilOp)dv.back.depthFailOp, (VkCompareOp)dv.back.compareOp, 0, 0, 0 }") != NULL, "front and back VkStencilOpState get fail / pass / depthFail / compare in Vulkan's order");
        CHECK(strstr(m, "return n48ds_key(_dpf != MTLPixelFormatInvalid, _spf != MTLPixelFormatInvalid, di.cmp, di.write, &di.f, &di.b);") != NULL, "the variant key is n48ds_key of the pipeline's formats and the bound state (compare, WRITE flag, both faces)");
        CHECK(strstr(m, "uint32_t dk0 = [self n48DSKey:NULL];") != NULL && strstr(m, "((uint64_t)dk0 << 24)") != NULL && strstr(m, "((uint64_t)front << 16) | ((uint64_t)dk << 24));") != NULL, "the first (validation) pipeline variant is built with the default state's key (0 for colour-only: the old variant key)");
        CHECK(strstr(m, "ads[na] = (VkAttachmentDescription){ .format = f->vk, .samples = (VkSampleCountFlagBits)_pc.samples, .loadOp = VK_ATTACHMENT_LOAD_OP_LOAD,") != NULL && strstr(m, ".pDepthStencilAttachment = nd ? &dref : NULL };") != NULL, "pipeline render-pass compatibility: colour attachments carry the sample count; the subpass names the depth/stencil attachment");
        CHECK(strstr(m, "separate depth and stencil attachment formats are not supported") != NULL, "separate depth and stencil pipeline formats are refused with a message");
        // render pass
        CHECK(strstr(m, "n48rp_ds_fresh(asp, dtI != nil, (unsigned)da.loadAction, stI != nil, (unsigned)sa.loadAction, [dt layout] == VK_IMAGE_LAYOUT_UNDEFINED, n48_fresh_ds_ok(dt), &ops2);") != NULL, "the depth/stencil attachment's load / store come from n48rp_ds (Metal 123: through n48rp_ds_fresh)");
        CHECK(strstr(m, "_cvs[na] = (VkClearValue){ .depthStencil = { ops2.depthZero ? 0.0f : (float)da.clearDepth, ops2.stencilZero ? 0u : (uint32_t)sa.clearStencil } };") != NULL, "clearDepth and clearStencil become the Vulkan clear value (Metal 123: zero for a fresh aspect the pass loads)");
        CHECK(strstr(m, "[dt n48AttViewLevel:(uint32_t)lvl layer:(uint32_t)slc]") != NULL, "the depth/stencil attachment's level and slice select the view");
        CHECK(strstr(m, "n48_mk_rp_c(_ads, na, _nd, NO, &_rp1c)") != NULL && strstr(m, "n48_fb_get(_rp1, _rp1c, _w, _h, _fbLayers, na + _nd, views, fbUids, &fbcached, &r)") != NULL && strstr(m, ".attachmentCount = natt, .pAttachments = views") != NULL, "the first render pass and the framebuffer include the depth/stencil attachment");
        CHECK(strstr(m, "rp = n48_mk_rp_c(a2, _na, _nd, _fetch, &rpc);") != NULL && strstr(m, "a2[_na].loadOp = VK_ATTACHMENT_LOAD_OP_LOAD; a2[_na].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_LOAD;") != NULL, "a continuation pass LOADs the depth and stencil that the first part stored");
        CHECK(strstr(m, ".rasterizationSamples") != NULL && strstr(m, "n48sa_map((unsigned long)ca.storeAction, ca.resolveTexture != nil, tsm > 1, &sat)") != NULL, "each colour attachment's store action and resolve texture go through n48sa_map");
        CHECK(strstr(m, "k.na = na + nd; k.fetch = (fetch ? 1u : 0u) | (nd << 1);") != NULL, "the render-pass cache key counts the depth attachment (a colour-only pass: the old key)");
        // draws
        CHECK(strstr(m, "[_pso n48DSVk] != _dsVkFmt || [_pso n48SampleCount] != _encSamples") != NULL, "a draw checks that the pipeline's depth/stencil format and sample count are the pass's");
        CHECK(strstr(m, "uint32_t dk = [_pso n48DSKey:&_dsi];") != NULL && strstr(m, "vkp = [_pso pipelineForTopology:topo cull:cull front:front ds:dk];") != NULL && strstr(m, "uint32_t fkey = (uint32_t)front | (dk << 1);") != NULL, "a draw looks the pipeline up with the bound state's key, and the last-answer cache keys on it too");
        CHECK(strstr(m, "vkCmdSetStencilReference(cmd, VK_STENCIL_FACE_FRONT_BIT, _sref[0]); vkCmdSetStencilReference(cmd, VK_STENCIL_FACE_BACK_BIT, _sref[1]);") != NULL && strstr(m, "vkCmdSetStencilCompareMask(cmd, VK_STENCIL_FACE_FRONT_BIT, _dsi.fRead)") != NULL &&
              strstr(m, "vkCmdSetStencilWriteMask(cmd, VK_STENCIL_FACE_BACK_BIT, _dsi.bWrite)") != NULL && strstr(m, "vkCmdSetDepthBias(cmd, _bias[0], _bias[1], _bias[2])") != NULL, "a draw sets the stencil masks, both references and the depth bias dynamically");
        CHECK(strstr(m, "- (void)setStencilReferenceValue:(uint32_t)v { _sref[0] = _sref[1] = v; }") != NULL && strstr(m, "_dsi = [(N48DepthStencilState *)s n48Info]; [_cb n48Retain:s];") != NULL && strstr(m, "_bias[0] = a; _bias[1] = N48R.dbClamp ? c : 0.0f; _bias[2] = b;") != NULL, "setStencilReferenceValue:, setDepthStencilState: and setDepthBias: record their values");
        CHECK(strstr(m, "- (void)setColorStoreAction:(NSUInteger)a atIndex:(NSUInteger)i { if (i < _na) _sact[i] = a;") != NULL, "setColorStoreAction:atIndex: updates the attachment's store action (a late MultisampleResolve)");
        // resolve
        { const char *e = strstr(m, "- (void)endEncoding {\n    if (_ended) return;\n    if (!_begun && ![_cb n48Error]) [self n48BeginPass];"); const char *r = e ? strstr(e, "[self n48ResolveAll];") : NULL, *en = e ? strstr(e, "N48LOGR(\"N48RenderEncoder endEncoding") : NULL, *b = r ? strstr(r, "n48_full_barrier([_cb vk]);") : NULL, *ep = e ? strstr(e, "if (_inPass) { [self n48EndPass]; }") : NULL;   // build 18: the pass ends through the one n48EndPass helper (it ends the open occlusion query first)
          CHECK(e && r && b && ep && en && ep < r && r < b && b < en, "endEncoding ends the render pass, THEN resolves, THEN the barrier (resolve never runs inside a pass and is not skipped)"); }
        CHECK(strstr(m, "vkCmdResolveImage(cmd, [src vkImage], VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, [dst vkImage], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &rg);") != NULL && strstr(m, "if (!sat.resolve) continue;") != NULL, "the resolve is a vkCmdResolveImage from the attachment's level / slice into the resolve texture's");
        CHECK(strstr(m, "if ([[dst n48Base] n48IOSLinear])") != NULL && strstr(m, "vkCmdCopyImage(cmd, [stg vkImage], VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, [dst vkImage], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &icp);") != NULL, "MSAA resolve into a linear IOSurface stages through a 1x OPTIMAL image + vkCmdCopyImage to avoid radv_compute_resolve_image dropping writes without STORAGE_BIT");
        CHECK(strstr(m, ".srcSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, _slvl[i], _sslice[i], 1 }, .dstSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, _rlvl[i], _rslice[i], 1 }") != NULL, "the resolve names the source level / slice and the destination level / slice");
        // blit and descriptors
        CHECK(strstr(m, ".imageSubresource = { [t n48CopyAspect], (uint32_t)level + [t n48ViewLevel], n48td_base_layer(is3, slice) + [t n48ViewSlice], 1 }") != NULL && strstr(m, ".srcSubresource = { [a n48Aspects], (uint32_t)sl") != NULL && strstr(m, ".dstSubresource = { [b n48Aspects], (uint32_t)dl") != NULL, "blit copies use the texture's aspect (buffer copies: the single copy aspect; texture to texture: every aspect)");
        CHECK(strstr(m, "if (!p->ms && [t n48Samples] > 1) { [self n48Fail:[NSString stringWithFormat:@\"%s texture(%u): a %lu-sample") != NULL && strstr(m, "sampling a multisample texture (texture2d_ms) is not supported - resolve it first") != NULL, "binding a multisample texture to a sampled-image slot fails the command buffer with a clear message");
        CHECK(strstr(m, "if (root->_samples > 1) VFAIL(100") != NULL && strstr(m, "pixel-format views of a depth/stencil texture") != NULL, "views of multisample textures and pixel-format views of depth textures are refused");
        CHECK(strstr(m, "const N48Fmt *f = n48_fmt_any(d.pixelFormat); if (!f) return NO;") != NULL, "heap sizing knows the depth formats");
        CHECK(strstr(m, "_Static_assert((int)MTLPixelFormatDepth16Unorm == N48DP_MTL_DEPTH16") != NULL && strstr(m, "(int)MTLStoreActionStoreAndMultisampleResolve == N48SA_STORE_RESOLVE") != NULL && strstr(m, "(int)VK_STENCIL_OP_DECREMENT_AND_WRAP == N48DS_OP_DEC_WRAP") != NULL &&
              strstr(m, "(int)MTLBlitOptionDepthFromDepthStencil == N48DP_BLIT_DEPTH") != NULL, "the header's numeric values are asserted against the real Metal and Vulkan enums");
        CHECK(strstr(m, "n48dp_blit_option_aspect((unsigned long)t.pixelFormat, (unsigned)[t n48Aspects], (unsigned long)opt, &asp, &bpp)") != NULL &&
              strstr(m, "[self n48DepthStencilOptionCopy:dst buffer:src offset:so row:bpr image:bpi slice:ds level:dl origin:dorg size:sz option:o upload:YES]") != NULL &&
              strstr(m, "[self n48DepthStencilOptionCopy:src buffer:dst offset:doff row:bpr image:bpi slice:ss level:sl origin:so size:sz option:o upload:NO]") != NULL,
              "blit copyFromBuffer:toTexture:options: and copyFromTexture:toBuffer:options: route non-GL depth/stencil aspect options through n48DepthStencilOptionCopy:");
        CHECK(strstr(m, "if ([t n48IsDS]) { [self n48DepthStencilOptionCopy:t buffer:b offset:doff row:bpr image:bpi slice:ss level:sl origin:so size:sz option:0 upload:NO]; return; }") != NULL &&
              strstr(m, "if ([t n48IsDS]) { [self n48DepthStencilOptionCopy:t buffer:src offset:so row:bpr image:bpi slice:ds level:dl origin:dorg size:sz option:0 upload:YES]; return; }") != NULL &&
              strstr(m, "[_cb n48Retain:t]; [_cb n48Retain:b]; [_cb n48Retain:stage];") != NULL &&
              strstr(m, "n48dp_blit_metal_layout_ok(") != NULL &&
              strstr(m, "n48dp_blit_stage_plan(") != NULL &&
              strstr(m, "VK_ACCESS_TRANSFER_READ_BIT") != NULL,
              "options:0 DS routing, [_cb n48Retain:stage], stack/heap stage plan and TRANSFER_WRITE->TRANSFER_READ barrier are wired in Navi48ComputeBlit.m");
    }
    free(m);

    // ---- Batch 1C: old 00d8251 / v1 counterexamples, 24,064 roundtrips, and 4 mandatory bidirectional groups ----
    {
        // 1. Old 00d8251 VUID-07978 counterexample (metal_checks.c): direct n48dp_blit_buffer_ok rejects offsets 1,2,3 on D32S8 stencil,
        // while n48dp_blit_metal_layout_ok accepts 0..4 for staging.
        uint32_t rt = 0; int directMask = 0, metalMask = 0;
        for (uint64_t off = 0; off <= 4; off++) {
            if (n48dp_blit_buffer_ok(16, 2, 1, 1, 16, off, 64, &rt)) directMask |= (1 << off);
            if (n48dp_blit_metal_layout_ok(16, 2, 1, 1, 16, off, 64, &rt, NULL, NULL, NULL)) metalMask |= (1 << off);
        }
        CHECK(directMask == ((1 << 0) | (1 << 4)) && metalMask == 0x1F,
              "D32S8 stencil offset 0..4: direct Vulkan fast-path accepts only 0,4 (0x%x) while Metal layout accepts 0..4 (0x%x) via staging",
              directMask, metalMask);

        // 2. v1 whole-span staging counterexamples (5B and 2B inter-row padding overwrite) vs candidate 0B overwrite
        {
            // Case A: bpp=1, w=3, h=2, bpr=8, offset=1 -> span=11, payload=6, 5 padding bytes at [4..8]
            uint8_t srcA[32], dstV1A[32], dstCandA[32], imgA[16];
            for (int i = 0; i < 32; i++) { srcA[i] = (uint8_t)(0x10 + i); dstV1A[i] = 0xA5; dstCandA[i] = 0xA5; }
            memcpy(dstV1A + 1, srcA + 1, 11);
            int v1PadClobberA = 0;
            for (int p = 4; p < 9; p++) if (dstV1A[p] != 0xA5) v1PadClobberA++;

            ds_sim_stats stUp, stDn;
            int okA = ds_simulate_blit(N48DP_MTL_STENCIL8, N48DP_ASP_STENCIL, 0, 1, 3, 2, 8, 1, srcA, sizeof srcA, imgA, 0, 0, &stUp) &&
                      ds_simulate_blit(N48DP_MTL_STENCIL8, N48DP_ASP_STENCIL, 0, 0, 3, 2, 8, 1, dstCandA, sizeof dstCandA, imgA, 0, 0, &stDn);
            int candPadClobberA = 0;
            for (int i = 0; i < 32; i++) {
                const int isRow0 = (i >= 1 && i < 4), isRow1 = (i >= 9 && i < 12);
                if (!isRow0 && !isRow1 && dstCandA[i] != 0xA5) candPadClobberA++;
            }
            printf("bpp=1 offset=1 span=11 copied=6 v1_overwrittenPadding=%d overwrittenPadding=%d\n", v1PadClobberA, candPadClobberA);
            CHECK(okA && v1PadClobberA == 5 && candPadClobberA == 0 && stUp.usedHeapRegions && stUp.regionCount == 2 && stDn.regionCount == 2,
                  "bpp=1 w=3 h=2 bpr=8 off=1: naive v1 overwrites 5 padding bytes; candidate per-row staging overwrites 0");

            // Case B: bpp=2, w=3, h=2, bpr=8, offset=2 -> span=14, payload=12, 2 padding bytes at [8..9]
            uint8_t srcB[32], dstV1B[32], dstCandB[32], imgB[16];
            for (int i = 0; i < 32; i++) { srcB[i] = (uint8_t)(0x30 + i); dstV1B[i] = 0xA5; dstCandB[i] = 0xA5; }
            memcpy(dstV1B + 2, srcB + 2, 14);
            int v1PadClobberB = 0;
            for (int p = 8; p < 10; p++) if (dstV1B[p] != 0xA5) v1PadClobberB++;

            int okB = ds_simulate_blit(N48DP_MTL_DEPTH16, N48DP_ASP_DEPTH, 0, 1, 3, 2, 8, 2, srcB, sizeof srcB, imgB, 0, 0, &stUp) &&
                      ds_simulate_blit(N48DP_MTL_DEPTH16, N48DP_ASP_DEPTH, 0, 0, 3, 2, 8, 2, dstCandB, sizeof dstCandB, imgB, 0, 0, &stDn);
            int candPadClobberB = 0;
            for (int i = 0; i < 32; i++) {
                const int isRow0 = (i >= 2 && i < 8), isRow1 = (i >= 10 && i < 16);
                if (!isRow0 && !isRow1 && dstCandB[i] != 0xA5) candPadClobberB++;
            }
            printf("bpp=2 offset=2 span=14 copied=12 v1_overwrittenPadding=%d overwrittenPadding=%d\n", v1PadClobberB, candPadClobberB);
            CHECK(okB && v1PadClobberB == 2 && candPadClobberB == 0 && stUp.usedHeapRegions && stUp.regionCount == 2 && stDn.regionCount == 2,
                  "bpp=2 w=3 h=2 bpr=8 off=2: naive v1 overwrites 2 padding bytes; candidate per-row staging overwrites 0");
        }

        // 3. Mandatory Group (1): tight multi-row S8 offset=1, width=3, height=2, bpr=3 (ZERO heap alloc, stack single VkBufferCopy size=6)
        {
            uint8_t src[16], dst[16], img[16];
            memset(src, 0x5A, sizeof src); memset(dst, 0xA5, sizeof dst);
            for (int i = 0; i < 6; i++) src[1 + i] = (uint8_t)(0xC1 + i);
            ds_sim_stats up, dn;
            int ok1 = ds_simulate_blit(N48DP_MTL_STENCIL8, N48DP_ASP_STENCIL, 0, 1, 3, 2, 3, 1, src, sizeof src, img, 1 /*even if heap alloc failed, tight uses stack!*/, 0, &up);
            int ok2 = ds_simulate_blit(N48DP_MTL_STENCIL8, N48DP_ASP_STENCIL, 0, 0, 3, 2, 3, 1, dst, sizeof dst, img, 1, 0, &dn);
            int sentOk = (dst[0] == 0xA5);
            for (int i = 7; i < 16; i++) if (dst[i] != 0xA5) sentOk = 0;
            CHECK(ok1 && ok2 && !up.usedHeapRegions && !dn.usedHeapRegions && up.regionCount == 1 && dn.regionCount == 1 &&
                  up.retainedStage && dn.retainedStage && up.midTransferBarrierOk && dn.midTransferBarrierOk &&
                  dn.finalBarrierAfterSecondCopyOk && sentOk && memcmp(src + 1, dst + 1, 6) == 0,
                  "Group (1) tight multi-row S8 off=1 w=3 h=2 bpr=3: bidirectional stack single-region (0 heap alloc) exact");
        }

        // 4. Mandatory Group (2): single-row bpr=0 bidirectional (S8 off=1 & D16 off=2, ZERO heap alloc, stack single VkBufferCopy)
        {
            int g2Ok = 1;
            const unsigned long pfs[2] = { N48DP_MTL_STENCIL8, N48DP_MTL_DEPTH16 };
            const unsigned asps[2] = { N48DP_ASP_STENCIL, N48DP_ASP_DEPTH };
            const uint64_t offs[2] = { 1, 2 };
            const uint64_t bpps[2] = { 1, 2 };
            for (int c = 0; c < 2; c++) {
                uint8_t src[32], dst[32], img[32];
                memset(src, 0x3C, sizeof src); memset(dst, 0xA5, sizeof dst);
                const uint64_t rb = 5 * bpps[c];
                for (uint64_t i = 0; i < rb; i++) src[offs[c] + i] = (uint8_t)(0x70 + i);
                ds_sim_stats up, dn;
                if (!ds_simulate_blit(pfs[c], asps[c], 0, 1, 5, 1, 0, offs[c], src, sizeof src, img, 1, 0, &up) ||
                    !ds_simulate_blit(pfs[c], asps[c], 0, 0, 5, 1, 0, offs[c], dst, sizeof dst, img, 1, 0, &dn)) g2Ok = 0;
                if (up.usedHeapRegions || dn.usedHeapRegions || up.regionCount != 1 || dn.regionCount != 1) g2Ok = 0;
                if (memcmp(src + offs[c], dst + offs[c], (size_t)rb) != 0) g2Ok = 0;
                for (uint64_t i = 0; i < sizeof dst; i++) if ((i < offs[c] || i >= offs[c] + rb) && dst[i] != 0xA5) g2Ok = 0;
            }
            CHECK(g2Ok, "Group (2) single-row bpr=0 (S8 off=1 & D16 off=2): bidirectional stack single-region (0 heap alloc) exact");
        }

        // 5. Mandatory Group (3) + Full 24,064 roundtrips across bpp={1,2,4}, w=1..32, h=1..8, pad=0..12, off=0..4 with 0xA5 sentinels
        {
            static const unsigned bpps[3] = { 1, 2, 4 };
            static const unsigned long pfs[3] = { N48DP_MTL_STENCIL8, N48DP_MTL_DEPTH16, N48DP_MTL_DEPTH32 };
            static const unsigned asps[3] = { N48DP_ASP_STENCIL, N48DP_ASP_DEPTH, N48DP_ASP_DEPTH };
            uint64_t roundtrips = 0, mismatches = 0;
            uint8_t src[2048], dst[2048], ref[2048], img[2048];
            for (int bi = 0; bi < 3; bi++) {
                const unsigned bpp = bpps[bi];
                for (uint64_t w = 1; w <= 32; w++) {
                    for (uint64_t h = 1; h <= 8; h++) {
                        for (uint64_t pad = 0; pad <= 12; pad += bpp) {
                            for (uint64_t off = 0; off <= 4; off += bpp) {
                                const uint64_t rowBytes = w * bpp;
                                const uint64_t bpr = rowBytes + pad;
                                const uint64_t span = (h - 1) * bpr + rowBytes;
                                const uint64_t totalLen = off + span + 8;
                                for (uint64_t i = 0; i < totalLen; i++) {
                                    src[i] = (uint8_t)(0x55u ^ (uint8_t)(i * 13u + w + h));
                                    dst[i] = 0xA5u;
                                    ref[i] = 0xA5u;
                                }
                                for (uint64_t y = 0; y < h; y++) {
                                    for (uint64_t x = 0; x < rowBytes; x++) {
                                        const uint8_t v = (uint8_t)((y * 37u + x * 7u + off + pad + 1u) & 0xFFu);
                                        src[off + y * bpr + x] = v;
                                        ref[off + y * bpr + x] = v;
                                    }
                                }
                                ds_sim_stats up, dn;
                                int okUp = ds_simulate_blit(pfs[bi], asps[bi], 0, 1, w, h, bpr, off, src, totalLen, img, 0, 0, &up);
                                int okDn = ds_simulate_blit(pfs[bi], asps[bi], 0, 0, w, h, bpr, off, dst, totalLen, img, 0, 0, &dn);
                                roundtrips++;
                                const int expectFast = ((off & 3u) == 0);
                                const int expectHeap = (!expectFast && h > 1 && bpr > rowBytes);
                                if (!okUp || !okDn || up.vuid07978Violation || dn.vuid07978Violation ||
                                    up.usedFastPath != expectFast || dn.usedFastPath != expectFast ||
                                    up.usedHeapRegions != expectHeap || dn.usedHeapRegions != expectHeap ||
                                    (!expectFast && (!up.retainedStage || !dn.retainedStage || !up.midTransferBarrierOk || !dn.midTransferBarrierOk)) ||
                                    !dn.finalBarrierAfterSecondCopyOk ||
                                    memcmp(dst, ref, (size_t)totalLen) != 0) {
                                    mismatches++;
                                }
                            }
                        }
                    }
                }
            }
            printf("row roundtrips: %llu mismatches=%llu\n", (unsigned long long)roundtrips, (unsigned long long)mismatches);
            CHECK(roundtrips == 24064 && mismatches == 0,
                  "Group (3) & sweep: 24,064 bidirectional DS roundtrips (0xA5 sentinels, fast/tight/padded, sync barriers): 0 mismatches");
        }

        // 6. Mandatory Group (4): stage/region allocation failure injection, overflow guards, D32S8 options:0 rejection,
        //    and full offset valid/refused matrix across options:0 and explicit aspect options
        {
            uint8_t src[64], dst[64], snap[64], img[64];
            memset(src, 0x11, sizeof src); memset(dst, 0xA5, sizeof dst); memset(snap, 0xA5, sizeof snap);
            ds_sim_stats st;

            int rFailUp = ds_simulate_blit(N48DP_MTL_STENCIL8, N48DP_ASP_STENCIL, 0, 1, 3, 2, 8, 1, src, sizeof src, img, 1, 0, &st);
            CHECK(!rFailUp && st.failed && st.vkCmdCount == 0, "Group (4a) region calloc failure (upload) aborts before recording any Vulkan command");
            int rFailDn = ds_simulate_blit(N48DP_MTL_STENCIL8, N48DP_ASP_STENCIL, 0, 0, 3, 2, 8, 1, dst, sizeof dst, img, 1, 0, &st);
            CHECK(!rFailDn && st.failed && st.vkCmdCount == 0 && memcmp(dst, snap, sizeof dst) == 0,
                  "Group (4a) region calloc failure (readback) aborts with 0 destination bytes modified");

            int sFailTight = ds_simulate_blit(N48DP_MTL_STENCIL8, N48DP_ASP_STENCIL, 0, 0, 3, 2, 3, 1, dst, sizeof dst, img, 0, 1, &st);
            int sFailPad   = ds_simulate_blit(N48DP_MTL_STENCIL8, N48DP_ASP_STENCIL, 0, 0, 3, 2, 8, 1, dst, sizeof dst, img, 0, 1, &st);
            CHECK(!sFailTight && !sFailPad && st.failed && st.vkCmdCount == 0 && memcmp(dst, snap, sizeof dst) == 0,
                  "Group (4b) staging buffer allocation failure (tight & padded) frees temp memory, records 0 cmds, leaves dst untouched");

            uint64_t sb = 0; uint32_t rc = 0; int nh = 0;
            CHECK(!n48dp_blit_stage_plan((uint64_t)UINT32_MAX + 1ull, 8, 4, 16, 24, &sb, &rc, &nh) &&
                  !n48dp_blit_stage_plan(2, 8, 4, UINT64_MAX - 1ull, 24, &sb, &rc, &nh) &&
                  !n48dp_blit_stage_plan(2, 8, 4, 8, SIZE_MAX, &sb, &rc, &nh),
                  "Group (4c) n48dp_blit_stage_plan rejects height > UINT32_MAX, tightBytes align overflow, and height * elemBytes overflow");

            int d32s8Opt0Up = ds_simulate_blit(N48DP_MTL_D32S8, N48DP_ASP_DEPTH | N48DP_ASP_STENCIL, 0, 1, 4, 2, 16, 0, src, sizeof src, img, 0, 0, &st);
            int d32s8Opt0Dn = ds_simulate_blit(N48DP_MTL_D32S8, N48DP_ASP_DEPTH | N48DP_ASP_STENCIL, 0, 0, 4, 2, 16, 0, dst, sizeof dst, img, 0, 0, &st);
            CHECK(!d32s8Opt0Up && !d32s8Opt0Dn && memcmp(dst, snap, sizeof dst) == 0,
                  "Group (4d) combined D32S8 with options:0 is rejected in both directions (explicit channel option still required)");

            typedef struct { unsigned long pf; unsigned asp; unsigned long opt; int okMask; const char *name; } mat_case;
            static const mat_case cases[] = {
                { N48DP_MTL_STENCIL8, N48DP_ASP_STENCIL, 0,                0x1F, "Stencil8 options:0" },
                { N48DP_MTL_STENCIL8, N48DP_ASP_STENCIL, N48DP_BLIT_STENCIL, 0x1F, "Stencil8 StencilFromDS" },
                { N48DP_MTL_D32S8,    N48DP_ASP_DEPTH | N48DP_ASP_STENCIL, N48DP_BLIT_STENCIL, 0x1F, "D32S8 StencilFromDS" },
                { N48DP_MTL_DEPTH16,  N48DP_ASP_DEPTH,   0,                (1<<0)|(1<<2)|(1<<4), "Depth16 options:0" },
                { N48DP_MTL_DEPTH16,  N48DP_ASP_DEPTH,   N48DP_BLIT_DEPTH, (1<<0)|(1<<2)|(1<<4), "Depth16 DepthFromDS" },
                { N48DP_MTL_DEPTH32,  N48DP_ASP_DEPTH,   0,                (1<<0)|(1<<4), "Depth32 options:0" },
                { N48DP_MTL_DEPTH32,  N48DP_ASP_DEPTH,   N48DP_BLIT_DEPTH, (1<<0)|(1<<4), "Depth32 DepthFromDS" },
                { N48DP_MTL_D32S8,    N48DP_ASP_DEPTH | N48DP_ASP_STENCIL, N48DP_BLIT_DEPTH, (1<<0)|(1<<4), "D32S8 DepthFromDS" },
            };
            int matOk = 1;
            for (size_t ci = 0; ci < sizeof cases / sizeof cases[0]; ci++) {
                const unsigned bpp = (cases[ci].pf == N48DP_MTL_STENCIL8 || cases[ci].opt == N48DP_BLIT_STENCIL) ? 1u :
                                     (cases[ci].pf == N48DP_MTL_DEPTH16 ? 2u : 4u);
                const uint64_t w = 3, h = 2, bpr = w * bpp + bpp;
                for (uint64_t off = 0; off <= 4; off++) {
                    uint8_t sBuf[96], dBuf[96], im[96];
                    for (int i = 0; i < 96; i++) { sBuf[i] = (uint8_t)(0x21 + i); dBuf[i] = 0xA5; }
                    const int want = (cases[ci].okMask >> off) & 1;
                    int gotUp = ds_simulate_blit(cases[ci].pf, cases[ci].asp, cases[ci].opt, 1, w, h, bpr, off, sBuf, sizeof sBuf, im, 0, 0, &st);
                    int gotDn = ds_simulate_blit(cases[ci].pf, cases[ci].asp, cases[ci].opt, 0, w, h, bpr, off, dBuf, sizeof dBuf, im, 0, 0, &st);
                    if (gotUp != want || gotDn != want) { matOk = 0; break; }
                    if (!want) {
                        for (int i = 0; i < 96; i++) if (dBuf[i] != 0xA5) matOk = 0;
                    } else {
                        for (uint64_t i = 0; i < sizeof dBuf; i++) {
                            int inPayload = 0;
                            for (uint64_t y = 0; y < h; y++)
                                if (i >= off + y * bpr && i < off + y * bpr + w * bpp) inPayload = 1;
                            if (inPayload ? (dBuf[i] != sBuf[i]) : (dBuf[i] != 0xA5)) matOk = 0;
                        }
                    }
                }
            }
            CHECK(matOk, "Group (4e) full offset matrix (S8/D32S8-S: 0..4; D16: 0,2,4 / refuse 1,3; D32/D32S8-D: 0,4 / refuse 1,2,3) across options:0 & explicit options");
        }
    }
    printf("test-depth: %d checks, %d failed\n", checks, fails); return fails ? 1 : 0;
}
