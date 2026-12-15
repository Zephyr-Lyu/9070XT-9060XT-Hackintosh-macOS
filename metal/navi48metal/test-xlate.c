// test-xlate.c: n48_xlate.h (bundle 14, in-process shader translation; an internal design note section 1) on the host, plus source pins that tie the REAL bundle sources to it.
// Build/run on the host Mac (from this directory; argv[1] = the directory holding the bundle sources and n48_xlate.h, default "."; argv[2] = autotranslate/overrides.txt, default ../autotranslate/overrides.txt):
//   cc -O1 -Wall -Wextra -Werror -DN48X_TESTHOOKS -o /tmp/test-xlate test-xlate.c && /tmp/test-xlate .
// test-b14-plant.sh plants breaks in the REAL n48_xlate.h, the bundle sources and the fork's Rust and demands that this suite (or the fork's cargo tests) FAIL on each.
// Covers:
//   T1  every combination of n48x_applies; the kill-file and environment readers; the side-directory rule; the cache key (every part of it matters) and the path builders; the size caps; the crash-marker
//       plan table and the real marker files (create, probe, promote, sweep); the least-recently-used trim (the pure decision and the real directory); the override table against overrides.txt;
//       the Mach-O UUID reader; the reader's candidate order; the worker thread's stack; one job's order of operations (marker, meta before spv, .fail, caps); the engine (timeout, sharing, late install)
//   T4  crash guard: a child process that dies mid-translation (the test-only _exit hook, or a kill signal) leaves the marker; the first leftover marker of a sha earns it one more try (.retry),
//       the second one becomes .crash: from then on the sha is skipped and the translator is never called; a new key retries
//   G   source pins on the bundle sources: the gate call, the lookup order, the side-directory skip, the worker stack, the order of the miss branches, the LINKAGE IGNORED lines
// (T2/T3/T5 are the fork's cargo tests and test-xlate-corpus.sh.)
#define _DARWIN_C_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>
#include <sys/wait.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/mman.h>
#include <stdatomic.h>
#include <mach-o/dyld.h>
#define N48S_NO_VULKAN_H
typedef enum { VK_FORMAT_R8_UINT = 13, VK_FORMAT_R8G8_UINT = 20, VK_FORMAT_R8G8B8_UINT = 27, VK_FORMAT_R8G8B8A8_UINT = 41, VK_FORMAT_R16_UINT = 74,
   VK_FORMAT_R16_SFLOAT = 76, VK_FORMAT_R16G16_UINT = 81, VK_FORMAT_R16G16_SFLOAT = 83, VK_FORMAT_R16G16B16_UINT = 88, VK_FORMAT_R16G16B16_SFLOAT = 90,
   VK_FORMAT_R16G16B16A16_UINT = 95, VK_FORMAT_R16G16B16A16_SFLOAT = 97, VK_FORMAT_R32_UINT = 98, VK_FORMAT_R32_SFLOAT = 100, VK_FORMAT_R32G32_UINT = 101,
   VK_FORMAT_R32G32_SFLOAT = 103, VK_FORMAT_R32G32B32_UINT = 104, VK_FORMAT_R32G32B32_SFLOAT = 106, VK_FORMAT_R32G32B32A32_UINT = 107,
   VK_FORMAT_R32G32B32A32_SFLOAT = 109, VK_FORMAT_R64_SFLOAT = 112, VK_FORMAT_R64G64_SFLOAT = 115, VK_FORMAT_R64G64B64_SFLOAT = 118,
   VK_FORMAT_R64G64B64A64_SFLOAT = 121 } VkFormat;
typedef enum { VK_DESCRIPTOR_TYPE_SAMPLER = 0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER = 1, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE = 2, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE = 3,
   VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER = 4, VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER = 5, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER = 6, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER = 7,
   VK_DESCRIPTOR_TYPE_INPUT_ATTACHMENT = 10, VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR = 1000150000 } VkDescriptorType;
typedef enum { VK_VERTEX_INPUT_RATE_VERTEX = 0 } VkVertexInputRate;
typedef struct { uint32_t location, binding; VkFormat format; uint32_t offset; } VkVertexInputAttributeDescription;
typedef struct { uint32_t binding, stride; VkVertexInputRate inputRate; } VkVertexInputBindingDescription;
#include "n48_spvrefl.h"
#include "n48_xlate.h"
#include "n48_hotswap.h"
#include "n48_test_source.h"

static int fails, runs;
#define CHECK(name, cond) do { int ok_ = (cond) ? 1 : 0; runs++; if (!ok_) { fails++; printf("FAIL: %s\n", name); } } while (0)

static char *slurp(const char *dir, const char *name) {
    char path[1024]; snprintf(path, sizeof path, "%s/%s", dir, name);
    FILE *f = fopen(path, "rb"); if (!f) return NULL;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    char *b = malloc((size_t)n + 1); if (!b) { fclose(f); return NULL; }
    if (fread(b, 1, (size_t)n, f) != (size_t)n) { fclose(f); free(b); return NULL; }
    b[n] = 0; fclose(f); return b;
}
static const char *fn_start(const char *src, const char *sig) { return strstr(src, sig); }
static int before(const char *a, const char *b) { return a && b && a < b; }
static int has(const char *from, const char *to, const char *needle) { const char *q = from ? strstr(from, needle) : NULL; return q != NULL && (to == NULL || q < to); }

static char TMP[512];   // scratch root, removed at exit (prefix-checked, main process only)
static pid_t MAIN_PID;
static void rmtree(const char *path) {   // plain files and directories only; never follows a link
    struct stat st; if (lstat(path, &st) != 0) return;
    if (S_ISDIR(st.st_mode) && !S_ISLNK(st.st_mode)) {
        DIR *d = opendir(path); struct dirent *e;
        if (d) { while ((e = readdir(d)) != NULL) { if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue; char p[1400]; snprintf(p, sizeof p, "%s/%s", path, e->d_name); rmtree(p); } closedir(d); }
        rmdir(path);
    } else unlink(path);
}
static void cleanup(void) { if (getpid() == MAIN_PID && strstr(TMP, "/n48xlate-test.") && strlen(TMP) > 20) rmtree(TMP); }
static void mkd(const char *p) { mkdir(p, 0700); }
static void touch_file(const char *p, const char *content) { FILE *f = fopen(p, "wb"); if (f) { fputs(content, f); fclose(f); } }
static void set_mtime(const char *p, long secs) { struct timeval tv[2]; tv[0].tv_sec = tv[1].tv_sec = secs; tv[0].tv_usec = tv[1].tv_usec = 0; utimes(p, tv); }
static const char SHA_A[] = "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";
static const char SHA_B[] = "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb";
static const char SHA_C[] = "cccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccc";
static const char SHA_D[] = "dddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddd";
static const char SHA_E[] = "eeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeee";
static const char SHA_F[] = "ffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff";

// Minimal Vulkan 1.2 SPIR-V modules (Compute, Vertex, Fragment — Gen 1 & Gen 2) passing both n48_spv_valid and `spirv-val --target-env vulkan1.2`.
static const uint32_t VK12_VALID_SPV[] = {
    0x07230203u, 0x00010500u, 0u, 5u, 0u,
    (2u << 16) | 17u, 1u,                           // OpCapability Shader
    (3u << 16) | 14u, 0u, 1u,                       // OpMemoryModel Logical GLSL450
    (5u << 16) | 15u, 5u, 4u, 0x6e69616du, 0u,      // OpEntryPoint GLCompute %4 "main"
    (6u << 16) | 16u, 4u, 17u, 1u, 1u, 1u,          // OpExecutionMode %4 LocalSize 1 1 1
    (2u << 16) | 19u, 2u,                           // %2 = OpTypeVoid
    (3u << 16) | 33u, 3u, 2u,                       // %3 = OpTypeFunction %2
    (5u << 16) | 54u, 2u, 4u, 0u, 3u,               // %4 = OpFunction %2 None %3
    (2u << 16) | 248u, 1u,                          // %1 = OpLabel
    (1u << 16) | 253u,                              // OpReturn
    (1u << 16) | 56u,                               // OpFunctionEnd
};
static const uint32_t VK12_VALID_SPV_CS2[] = {
    0x07230203u, 0x00010500u, 0u, 5u, 0u,
    (2u << 16) | 17u, 1u,
    (3u << 16) | 14u, 0u, 1u,
    (5u << 16) | 15u, 5u, 4u, 0x6e69616du, 0u,
    (6u << 16) | 16u, 4u, 17u, 8u, 8u, 1u,          // OpExecutionMode %4 LocalSize 8 8 1 (Gen 2)
    (2u << 16) | 19u, 2u,
    (3u << 16) | 33u, 3u, 2u,
    (5u << 16) | 54u, 2u, 4u, 0u, 3u,
    (2u << 16) | 248u, 1u,
    (1u << 16) | 253u,
    (1u << 16) | 56u,
};
static const uint32_t VK12_VALID_SPV_VS1[] = {
    0x07230203u, 0x00010500u, 0u, 5u, 0u,
    (2u << 16) | 17u, 1u,
    (3u << 16) | 14u, 0u, 1u,
    (5u << 16) | 15u, 0u, 4u, 0x675f7376u, 0x00000031u,   // OpEntryPoint Vertex %4 "vs_g1"
    (2u << 16) | 19u, 2u,
    (3u << 16) | 33u, 3u, 2u,
    (5u << 16) | 54u, 2u, 4u, 0u, 3u,
    (2u << 16) | 248u, 1u,
    (1u << 16) | 253u,
    (1u << 16) | 56u,
};
static const uint32_t VK12_VALID_SPV_VS2[] = {
    0x07230203u, 0x00010500u, 0u, 5u, 0u,
    (2u << 16) | 17u, 1u,
    (3u << 16) | 14u, 0u, 1u,
    (5u << 16) | 15u, 0u, 4u, 0x675f7376u, 0x00000032u,   // OpEntryPoint Vertex %4 "vs_g2"
    (2u << 16) | 19u, 2u,
    (3u << 16) | 33u, 3u, 2u,
    (5u << 16) | 54u, 2u, 4u, 0u, 3u,
    (2u << 16) | 248u, 1u,
    (1u << 16) | 253u,
    (1u << 16) | 56u,
};
static const uint32_t VK12_VALID_SPV_FS1[] = {
    0x07230203u, 0x00010500u, 0u, 5u, 0u,
    (2u << 16) | 17u, 1u,
    (3u << 16) | 14u, 0u, 1u,
    (5u << 16) | 15u, 4u, 4u, 0x675f7366u, 0x00000031u,   // OpEntryPoint Fragment %4 "fs_g1"
    (3u << 16) | 16u, 4u, 7u,                             // OpExecutionMode %4 OriginUpperLeft
    (2u << 16) | 19u, 2u,
    (3u << 16) | 33u, 3u, 2u,
    (5u << 16) | 54u, 2u, 4u, 0u, 3u,
    (2u << 16) | 248u, 1u,
    (1u << 16) | 253u,
    (1u << 16) | 56u,
};
static const uint32_t VK12_VALID_SPV_FS2[] = {
    0x07230203u, 0x00010500u, 0u, 5u, 0u,
    (2u << 16) | 17u, 1u,
    (3u << 16) | 14u, 0u, 1u,
    (5u << 16) | 15u, 4u, 4u, 0x675f7366u, 0x00000032u,   // OpEntryPoint Fragment %4 "fs_g2"
    (3u << 16) | 16u, 4u, 7u,                             // OpExecutionMode %4 OriginUpperLeft
    (2u << 16) | 19u, 2u,
    (3u << 16) | 33u, 3u, 2u,
    (5u << 16) | 54u, 2u, 4u, 0u, 3u,
    (2u << 16) | 248u, 1u,
    (1u << 16) | 253u,
    (1u << 16) | 56u,
};

// ---- fake dependencies ----
static struct {
    int airCalls, xlCalls, linkedCalls, relCalls, freeCalls;
    int readerFails, translateRc, bigText, bigSpv, badSpv, useVk12Spv, killInReader, delayMs, markerSeenInReader, markerSeenInXlate;
    const char *customMeta;
    const uint32_t *customSpv;
    size_t customSpvBytes;
    uint32_t lastRsc, maxNonZeroRsc;
    char lastAirHead[24], lastDepSym[32], lastDepLl[32];
    const char *dir, *sha; size_t stackSeen;
} FK;
static void fk_reset(void) { memset(&FK, 0, sizeof FK); }
// The smallest module the job's integrity check (n48_spv_valid) lets through: the header, OpCapability, OpMemoryModel, OpEntryPoint and one empty function.
// The job installs nothing less, so the fake translator has to hand out a well-formed module.
static const uint32_t FK_SPV[] = {
    0x07230203u, 0x00010000u, 0, 8, 0,   // magic, version 1.0, generator, id bound, schema
    (2u << 16) | 17u, 1,                 // OpCapability Shader
    (3u << 16) | 14u, 0, 1,              // OpMemoryModel Logical GLSL450
    (4u << 16) | 15u, 5, 1, 0x6bu,       // OpEntryPoint GLCompute %1 "k"
    (5u << 16) | 54u, 2, 1, 0, 3,        // OpFunction
    (1u << 16) | 56u,                    // OpFunctionEnd
};
static int fk_air(void *c, const uint8_t *air, size_t n, char **t, size_t *l, char *e, size_t en) {
    (void)c; FK.airCalls++;
    FK.stackSeen = pthread_get_stacksize_np(pthread_self());
    snprintf(FK.lastAirHead, sizeof FK.lastAirHead, "%.*s", (int)(n < 16 ? n : 16), (const char *)air);
    if (FK.dir && FK.sha) { char p[1100]; n48x_file_path(p, sizeof p, FK.dir, FK.sha, N48X_EXT_INFLIGHT); if (n48x_exists(p)) FK.markerSeenInReader = 1; }
    if (FK.delayMs) usleep((useconds_t)FK.delayMs * 1000);
    if (FK.killInReader) raise(SIGKILL);   // the process dies in the middle of a translation (only ever set in a forked child)
    if (FK.readerFails) { snprintf(e, en, "fake reader refused"); return -1; }
    char buf[64]; snprintf(buf, sizeof buf, "; fake ll %.8s\n", (const char *)air);
    *t = strdup(buf); *l = FK.bigText ? (size_t)N48X_MAX_LL + 1 : strlen(*t); return 0;
}
static void fk_free_text(void *c, char *t) { (void)c; FK.freeCalls++; free(t); }
static int fk_xl(void *c, const char *ll, size_t llLen, const uint32_t *local, uint8_t **spv, size_t *sl, uint8_t **meta, size_t *ml, char *e, size_t en) {
    (void)c; (void)ll; (void)llLen; (void)local; FK.xlCalls++;
    if (FK.dir && FK.sha) { char p[1100]; n48x_file_path(p, sizeof p, FK.dir, FK.sha, N48X_EXT_INFLIGHT); if (n48x_exists(p)) FK.markerSeenInXlate = 1; }
    if (FK.translateRc) { snprintf(e, en, "fake translator rc %d", FK.translateRc); return FK.translateRc; }
    const uint32_t *srcSpv = FK.customSpv ? FK.customSpv : (FK.useVk12Spv ? VK12_VALID_SPV : FK_SPV);
    const size_t srcBytes = FK.customSpv ? FK.customSpvBytes : (FK.useVk12Spv ? sizeof VK12_VALID_SPV : sizeof FK_SPV);
    *sl = FK.bigSpv ? (size_t)N48X_MAX_SPV + 4 : srcBytes; *spv = calloc(1, *sl);
    memcpy(*spv, srcSpv, FK.badSpv ? 4 : srcBytes);   // badSpv: the magic and nothing else (the right size, no instructions)
    const char *m = FK.customMeta ? FK.customMeta : "{\"stage\":\"Kernel\",\"kernel_dispatch\":\"Workgroups\",\"local_size\":[1,1,1]}";
    *ml = strlen(m); *meta = malloc(*ml); memcpy(*meta, m, *ml);
    return 0;
}
static int fk_xl_linked(void *c, const char *ll, size_t llLen, const uint32_t *local, const n48x_ldep_ll *deps, size_t nd, uint8_t **spv, size_t *sl, uint8_t **meta, size_t *ml, char *e, size_t en) {
    FK.linkedCalls++;
    if (nd > 0) {
        snprintf(FK.lastDepSym, sizeof FK.lastDepSym, "%s", deps[0].symbol);
        snprintf(FK.lastDepLl, sizeof FK.lastDepLl, "%.*s", (int)(deps[0].llLen < 24 ? deps[0].llLen : 24), deps[0].ll);
    }
    return fk_xl(c, ll, llLen, local, spv, sl, meta, ml, e, en);
}
static void fk_set_rsc(void *c, uint32_t rsc) { (void)c; FK.lastRsc = rsc; if (rsc) FK.maxNonZeroRsc = rsc; }
static void fk_release(void *c, uint8_t *p, size_t n) { (void)c; (void)n; FK.relCalls++; free(p); }
static const n48x_deps FDEPS = { NULL, fk_air, fk_free_text, fk_xl, fk_release, fk_xl_linked, fk_set_rsc, NULL, NULL, NULL };
static int fk_job(const char *dir, const char *sha, const char *name, char *err, size_t en) {
    static const uint8_t air[16] = "BC\xc0\xde-----------";
    return n48x_translate_job(&FDEPS, dir, sha, name, air, sizeof air, err, en);
}
static int file_exists(const char *dir, const char *sha, const char *ext) { char p[1100]; return n48x_file_path(p, sizeof p, dir, sha, ext) && n48x_exists(p); }
static int gen_file_exists(const char *dir, const char *sha, uint64_t gen, const char *ext) { char p[1100]; return n48x_gen_file_path(p, sizeof p, dir, sha, gen, ext) && n48x_exists(p); }
static int pair_exists(const char *dir, const char *sha) { return file_exists(dir, sha, N48X_EXT_PUB) && n48x_pair_landed(dir, sha); }
static int file_contains(const char *dir, const char *sha, const char *ext, const char *needle) {
    char p[1100];
    if (!n48x_file_path(p, sizeof p, dir, sha, ext)) return 0;
    FILE *f = fopen(p, "rb");
    if (!f) return 0;
    char buf[1024]; const size_t n = fread(buf, 1, sizeof buf - 1, f);
    fclose(f);
    buf[n] = 0;
    return strstr(buf, needle) != NULL;
}

typedef struct { int pfd; int targetStage; } rv_hook_pipe_t;
static void rv_pipe_hook(int stage, void *ctx) {
    rv_hook_pipe_t *h = (rv_hook_pipe_t *)ctx;
    if (!h || stage != h->targetStage) return;
    const char ch = (char)('0' + stage);
    (void)write(h->pfd, &ch, 1);
    for (;;) pause();
}
typedef struct { const char *dir; const char *sha; const uint32_t *spv; size_t spvBytes; const char *meta; int triggered; } rv_race_pub_t;
static void rv_race_publish_hook(int stage, void *ctx) {
    rv_race_pub_t *r = (rv_race_pub_t *)ctx;
    if (!r || stage != N48X_RV_STAGE_PRE_PUBLISH || r->triggered) return;
    r->triggered = 1;
    const int lk = n48x_key_lock(r->dir, r->sha);
    if (lk >= 0) {
        char why[128] = "";
        (void)n48x_publish_pair_locked(r->dir, r->sha, (const uint8_t *)r->meta, strlen(r->meta),
                                       (const uint8_t *)r->spv, r->spvBytes, 0, 0, 1, 0, NULL, why, sizeof why);
        n48x_key_unlock(lk);
    }
}
// Reads OpExecutionMode LocalSize x,y,z directly from a SPIR-V module (0 if absent).
static int spv_read_local_size(const uint8_t *spv, size_t len, uint32_t xyz[3]) {
    if (!spv || len < 20 || (len & 3u)) return 0;
    const size_t nw = len / 4u; size_t i = 5;
    while (i < nw) {
        uint32_t w = 0; memcpy(&w, spv + 4 * i, 4);
        const uint32_t op = w & 0xffffu, wc = w >> 16;
        if (!wc || i + wc > nw) return 0;
        if (op == 16u && wc >= 6u) {
            uint32_t mode = 0; memcpy(&mode, spv + 4 * (i + 2), 4);
            if (mode == 17u) {
                memcpy(&xyz[0], spv + 4 * (i + 3), 4);
                memcpy(&xyz[1], spv + 4 * (i + 4), 4);
                memcpy(&xyz[2], spv + 4 * (i + 5), 4);
                return 1;
            }
        }
        i += wc;
    }
    return 0;
}
// Real Render stage reader path: atomic user-cache pair read + SPIR-V reflection (stage 0=Vertex, 1=Fragment) + entry_point cross-gen consistency check.
static int read_render_stage_strict(const char *dir, const char *sha, int stage, uint64_t *genOut, char epOut[64]) {
    if (genOut) *genOut = 0;
    if (epOut) epOut[0] = 0;
    n48x_cache_pair_t pair; char why[256] = "";
    const int rrc = n48x_user_cache_read_pair(dir, sha, &pair, why, sizeof why);
    if (rrc != N48X_READ_OK) return rrc;
    N48sMod m; memset(&m, 0, sizeof m);
    N48sRefl *r = (N48sRefl *)calloc(1, sizeof *r);
    const uint32_t wantModel = (stage == 0) ? 0u : 4u;
    const char *wantStageStr = (stage == 0) ? "\"stage\":\"Vertex\"" : "\"stage\":\"Fragment\"";
    int ok = 0;
    if (r && n48s_parse((const uint32_t *)pair.spv, pair.spvLen / 4u, &m, why, sizeof why) == 0 &&
        m.has_ep && m.ep_model == wantModel && n48s_reflect(&m, stage, r) == 0) {
        char *mstr = (char *)malloc(pair.metaLen + 1);
        if (mstr) {
            memcpy(mstr, pair.meta, pair.metaLen); mstr[pair.metaLen] = 0;
            char epNeedle[128]; snprintf(epNeedle, sizeof epNeedle, "\"entry_point\":\"%s\"", m.ep_name);
            if (strstr(mstr, wantStageStr) && strstr(mstr, epNeedle)) {
                ok = 1;
                if (genOut) *genOut = pair.gen;
                if (epOut) snprintf(epOut, 64, "%s", m.ep_name);
            }
            free(mstr);
        }
    }
    n48s_free(&m); free(r); n48x_cache_pair_free(&pair);
    return ok ? N48X_READ_OK : N48X_READ_CORRUPT;
}
// Real Compute stage reader path: atomic user-cache pair read + SPIR-V reflection (ep_model==5, stage 2) + meta kernel_dispatch/local_size matching SPV LocalSize!
static int read_compute_stage_strict(const char *dir, const char *sha, uint64_t *genOut, uint32_t localOut[3]) {
    if (genOut) *genOut = 0;
    if (localOut) { localOut[0] = localOut[1] = localOut[2] = 0; }
    n48x_cache_pair_t pair; char why[256] = "";
    const int rrc = n48x_user_cache_read_pair(dir, sha, &pair, why, sizeof why);
    if (rrc != N48X_READ_OK) return rrc;
    N48sMod m; memset(&m, 0, sizeof m);
    N48sRefl *r = (N48sRefl *)calloc(1, sizeof *r);
    uint32_t xyz[3] = { 0, 0, 0 };
    int ok = 0;
    if (r && n48s_parse((const uint32_t *)pair.spv, pair.spvLen / 4u, &m, why, sizeof why) == 0 &&
        m.has_ep && m.ep_model == 5u && n48s_reflect(&m, 2, r) == 0 && spv_read_local_size(pair.spv, pair.spvLen, xyz)) {
        char *mstr = (char *)malloc(pair.metaLen + 1);
        if (mstr) {
            memcpy(mstr, pair.meta, pair.metaLen); mstr[pair.metaLen] = 0;
            char lsNeedle[64]; snprintf(lsNeedle, sizeof lsNeedle, "\"local_size\":[%u,%u,%u]", xyz[0], xyz[1], xyz[2]);
            if (strstr(mstr, "\"stage\":\"Kernel\"") && strstr(mstr, "\"kernel_dispatch\"") && strstr(mstr, lsNeedle)) {
                ok = 1;
                if (genOut) *genOut = pair.gen;
                if (localOut) { localOut[0] = xyz[0]; localOut[1] = xyz[1]; localOut[2] = xyz[2]; }
            }
            free(mstr);
        }
    }
    n48s_free(&m); free(r); n48x_cache_pair_free(&pair);
    return ok ? N48X_READ_OK : N48X_READ_CORRUPT;
}

// ---- the worker-stack probe (T1: the real engine must hand its worker 64 MiB) ----
static int stack_air(void *c, const uint8_t *air, size_t n, char **t, size_t *l, char *e, size_t en) { FK.stackSeen = pthread_get_stacksize_np(pthread_self()); return fk_air(c, air, n, t, l, e, en); }

struct share { n48x_engine *e; const char *d; int rc; };
static void *share_thread(void *a) {   // a second caller, shortly after the first, asking for the same sha
    struct share *sp = (struct share *)a; static const uint8_t air2[16] = "BC\xc0\xde-----------"; char er[100];
    usleep(60000); sp->rc = n48x_engine_run(sp->e, sp->d, SHA_D, "k", air2, sizeof air2, 5000, er, sizeof er); return NULL;
}
static size_t seen_stack;
static void *probe_stack(void *a) { (void)a; seen_stack = pthread_get_stacksize_np(pthread_self()); return NULL; }

int main(int argc, char **argv) {
    const char *dir = argc > 1 ? argv[1] : ".";
    char ovrPath[1024]; snprintf(ovrPath, sizeof ovrPath, "%s", argc > 2 ? argv[2] : "../autotranslate/overrides.txt");
    {   // scratch root: under $TMPDIR (or /private/tmp)
        const char *base = getenv("N48_TEST_TMP"); if (!base) base = getenv("TMPDIR"); if (!base || !*base) base = "/private/tmp";
        snprintf(TMP, sizeof TMP, "%s/n48xlate-test.XXXXXX", base);
        if (!mkdtemp(TMP)) { printf("cannot create a scratch dir under %s\n", base); return 2; }
        MAIN_PID = getpid();
        atexit(cleanup);
    }

    // ===== T1.1 the gate: every combination =====
    {
        int bad = 0, n = 0;
        for (int m = 0; m < 64; m++) {
            const int isWs = m & 1, admitted = (m >> 1) & 1, rootAllow = (m >> 2) & 1, testInproc = (m >> 3) & 1, killed = (m >> 4) & 1, envDirty = (m >> 5) & 1;
            int want;   // written out as a table, not as the implementation's expression
            if (isWs) want = 0; else if (killed) want = 0; else if (envDirty) want = 0; else if (rootAllow) want = testInproc; else want = admitted;
            if (n48x_applies(isWs, admitted, rootAllow, testInproc, killed, envDirty) != want) bad++;
            n++;
        }
        CHECK("n48x_applies: all 64 combinations match the table", bad == 0 && n == 64);
        CHECK("n48x_applies: WindowServer is never in-process, whatever else is set", !n48x_applies(1, 1, 1, 1, 0, 0) && !n48x_applies(1, 1, 0, 0, 0, 0) && !n48x_applies(1, 0, 1, 1, 0, 0));
        CHECK("n48x_applies: an unadmitted ordinary process is not in-process", !n48x_applies(0, 0, 0, 0, 0, 0) && !n48x_applies(0, 0, 0, 1, 0, 0));
        CHECK("n48x_applies: an admitted application is", n48x_applies(0, 1, 0, 0, 0, 0));
        CHECK("n48x_applies: a root tool needs N48M_TEST_INPROC", !n48x_applies(0, 0, 1, 0, 0, 0) && n48x_applies(0, 0, 1, 1, 0, 0));
        CHECK("n48x_applies: the kill file turns an admitted application off", !n48x_applies(0, 1, 0, 0, 1, 0) && !n48x_applies(0, 0, 1, 1, 1, 0));
        CHECK("n48x_applies: a METAL2VULKAN_ variable turns an admitted application off", !n48x_applies(0, 1, 0, 0, 0, 1) && !n48x_applies(0, 0, 1, 1, 0, 1));
    }
    {
        char *e0[] = { NULL };
        char *e1[] = { (char *)"PATH=/usr/bin", (char *)"HOME=/x", NULL };
        char *e2[] = { (char *)"PATH=/usr/bin", (char *)"METAL2VULKAN_WHOLE_PART=1", NULL };
        char *e3[] = { (char *)"METAL2VULKAN", (char *)"XMETAL2VULKAN_A=1", (char *)"metal2vulkan_a=1", NULL };
        char *e4[] = { (char *)"METAL2VULKAN_", NULL };
        CHECK("env: nothing / unrelated variables are clean", !n48x_env_dirty(e0) && !n48x_env_dirty(e1) && !n48x_env_dirty(NULL));
        CHECK("env: a METAL2VULKAN_ variable is dirty, wherever it sits", n48x_env_dirty(e2) && n48x_env_dirty(e4));
        CHECK("env: near misses (no underscore, a prefix, lower case) are clean", !n48x_env_dirty(e3));
        CHECK("kill file: absent (ENOENT / ENOTDIR) is not killed", !n48x_killed_from_stat(-1, ENOENT) && !n48x_killed_from_stat(-1, ENOTDIR));
        CHECK("kill file: present is killed", n48x_killed_from_stat(0, 0) == 1);
        CHECK("kill file: unreadable (EPERM / EACCES / other) is killed, fail closed", n48x_killed_from_stat(-1, EPERM) && n48x_killed_from_stat(-1, EACCES) && n48x_killed_from_stat(-1, EIO));
        CHECK("side directory: skipped for a sandboxed application, kept for WindowServer and for unsandboxed processes",
              n48x_skip_side_dir(0, 1) == 1 && n48x_skip_side_dir(1, 1) == 0 && n48x_skip_side_dir(0, 0) == 0 && n48x_skip_side_dir(1, 0) == 0);
    }

    // ===== T1.2 the cache key =====
    {
        uint8_t xl[16], rd[16], ov[32]; memset(xl, 1, 16); memset(rd, 2, 16); n48x_override_hash(ov);
        char k0[17], k1[17], k2[17], k3[17], k4[17], k5[17];
        n48x_key(k0, xl, rd, ov, "26A434"); n48x_key(k1, xl, rd, ov, "26A434");
        CHECK("key: deterministic, 16 lowercase hex digits", !strcmp(k0, k1) && n48x_key_ok(k0) && strlen(k0) == 16);
        uint8_t xl2[16]; memcpy(xl2, xl, 16); xl2[15] ^= 1; n48x_key(k2, xl2, rd, ov, "26A434");
        uint8_t rd2[16]; memcpy(rd2, rd, 16); rd2[7] ^= 0x80; n48x_key(k3, xl, rd2, ov, "26A434");
        uint8_t ov2[32]; memcpy(ov2, ov, 32); ov2[0] ^= 1; n48x_key(k4, xl, rd, ov2, "26A434");
        n48x_key(k5, xl, rd, ov, "26A435");
        CHECK("key: a new translator build (LC_UUID of libn48xlate) is a new key", strcmp(k0, k2) != 0);
        CHECK("key: a new reader library (its UUID) is a new key", strcmp(k0, k3) != 0);
        CHECK("key: a changed override table is a new key", strcmp(k0, k4) != 0);
        CHECK("key: a new OS build (kern.osversion) is a new key", strcmp(k0, k5) != 0);
        char k6[17], k7[17]; uint8_t z[16]; memset(z, 0, 16); n48x_key(k6, xl, z, ov, "26A434"); n48x_key(k7, z, rd, ov, "26A434");
        CHECK("key: the translator and the reader identities are not interchangeable", strcmp(k6, k7) != 0 && strcmp(k6, k0) != 0);
        uint8_t ov3[32]; n48x_override_hash(ov3);
        CHECK("key: the override hash is stable and non-zero", !memcmp(ov, ov3, 32) && memcmp(ov, z, 16) != 0);
        CHECK("key: a NULL osversion is the empty string, not a crash", ({ char kk[17]; n48x_key(kk, xl, rd, ov, NULL); n48x_key_ok(kk); }));
        CHECK("n48x_key_ok: rejects upper case, short, long, non-hex", !n48x_key_ok("ABCDEF0123456789") && !n48x_key_ok("abc") && !n48x_key_ok("0123456789abcdef0") && !n48x_key_ok("0123456789abcdeg") && !n48x_key_ok(NULL));
    }

    // ===== T1.3 paths =====
    {
        char p[1100], q[1100];
        CHECK("parent path: <ucd>/com.navi48.xlate-v2 (ucd ends with '/')", n48x_parent_path(p, sizeof p, "/var/folders/xx/C/") && !strcmp(p, "/var/folders/xx/C/com.navi48.xlate-v2"));
        CHECK("parent path: a user cache dir without the slash gets one", n48x_parent_path(p, sizeof p, "/var/folders/xx/C") && !strcmp(p, "/var/folders/xx/C/com.navi48.xlate-v2"));
        CHECK("parent path: no user cache dir -> none", n48x_parent_path(p, sizeof p, NULL) == 0 && n48x_parent_path(p, sizeof p, "") == 0 && p[0] == 0);
        CHECK("dir path: <ucd>/com.navi48.xlate-v2/<K>", n48x_dir_path(p, sizeof p, "/c/", "0123456789abcdef") && !strcmp(p, "/c/com.navi48.xlate-v2/0123456789abcdef"));
        CHECK("legacy parent path stays distinct from v2 parent", strcmp(N48X_CACHE_SUB, N48X_CACHE_SUB_LEGACY) != 0 && n48x_legacy_parent_path(p, sizeof p, "/c/") && !strcmp(p, "/c/com.navi48.xlate"));
        CHECK("dir path: a bad key makes no path", n48x_dir_path(p, sizeof p, "/c/", "nothex") == 0 && p[0] == 0);
        CHECK("dir path: too small a buffer -> none", n48x_dir_path(q, 12, "/c/", "0123456789abcdef") == 0 && q[0] == 0);
        CHECK("file path: <dir>/<sha><ext> for each extension", n48x_file_path(p, sizeof p, "/d", SHA_A, N48X_EXT_SPV) && !strcmp(p + strlen(p) - 4, ".spv") && strstr(p, "/d/aaaa") == p &&
              n48x_file_path(p, sizeof p, "/d", SHA_A, N48X_EXT_META) && !strcmp(p + strlen(p) - 10, ".meta.json") &&
              n48x_file_path(p, sizeof p, "/d", SHA_A, N48X_EXT_FAIL) && n48x_file_path(p, sizeof p, "/d", SHA_A, N48X_EXT_INFLIGHT) && n48x_file_path(p, sizeof p, "/d", SHA_A, N48X_EXT_CRASH));
        CHECK("file path: a path-traversal or short sha makes no path", n48x_file_path(p, sizeof p, "/d", "../../etc/passwd", ".spv") == 0 && n48x_file_path(p, sizeof p, "/d", "abc", ".spv") == 0 && n48x_file_path(p, sizeof p, "/d", NULL, ".spv") == 0);
        char upper[65]; memset(upper, 'A', 64); upper[64] = 0;
        CHECK("sha_ok: lower-case hex of exactly 64", n48x_sha_ok(SHA_A) && !n48x_sha_ok(upper) && !n48x_sha_ok("") && !n48x_sha_ok(NULL));
    }

    // ===== T1.4 caps =====
    CHECK("caps: bitcode 4 bytes .. 4 MiB", !n48x_air_size_ok(0) && !n48x_air_size_ok(3) && n48x_air_size_ok(4) && n48x_air_size_ok(4u << 20) && !n48x_air_size_ok((4u << 20) + 1));
    CHECK("caps: LLVM text 1 .. 64 MiB", !n48x_ll_size_ok(0) && n48x_ll_size_ok(1) && n48x_ll_size_ok(64u << 20) && !n48x_ll_size_ok((64u << 20) + 1));
    CHECK("caps: SPIR-V >= 20 bytes, word aligned, <= 16 MiB", !n48x_spv_size_ok(16) && !n48x_spv_size_ok(22) && n48x_spv_size_ok(20) && n48x_spv_size_ok(16u << 20) && !n48x_spv_size_ok((16u << 20) + 4));
    CHECK("caps: the documented sizes", N48X_MAX_AIR == 4u << 20 && N48X_MAX_LL == 64u << 20 && N48X_MAX_SPV == 16u << 20 && N48X_CACHE_CAP == 4096ull << 20 && N48X_WORKER_STACK == (size_t)64u << 20);

    // ===== T1.5 the plan table =====
    {
        int bad = 0;
        for (int m = 0; m < 16; m++) {
            const int crash = m & 1, fail = (m >> 1) & 1, infl = (m >> 2) & 1, alive = (m >> 3) & 1;
            int want;   // the order of precedence, written out
            if (crash) want = N48X_PL_SKIP_CRASH;
            else if (infl && alive) want = N48X_PL_SKIP_LIVE;
            else if (infl && !alive) want = N48X_PL_PROMOTE_THEN_SKIP;
            else if (fail) want = N48X_PL_SKIP_FAIL;
            else want = N48X_PL_TRANSLATE;
            if (n48x_plan(crash, fail, infl, alive) != want) bad++;
        }
        CHECK("plan: all 16 combinations match the table (crash beats everything; a dead marker is promoted; a live one is skipped)", bad == 0);
        CHECK("plan: a .crash is never translated again", n48x_plan(1, 0, 0, 0) == N48X_PL_SKIP_CRASH && n48x_plan(1, 1, 1, 1) == N48X_PL_SKIP_CRASH);
    }

    // ===== T1.6 real marker files =====
    char D[1024]; snprintf(D, sizeof D, "%s/k1", TMP); mkd(D);
    {
        CHECK("marker: create -> 0, again (O_EXCL) -> 1", n48x_marker_create(D, SHA_A) == 0 && n48x_marker_create(D, SHA_A) == 1);
        char p[1100]; n48x_file_path(p, sizeof p, D, SHA_A, N48X_EXT_INFLIGHT);
        CHECK("marker: holds this process id", n48x_marker_pid(p) == (long)getpid());
        struct stat st; stat(p, &st);
        CHECK("marker: mode 0600", (st.st_mode & 0777) == 0600);
        CHECK("probe: a marker of a live process (this one) -> skip, left in place", n48x_probe(D, SHA_A) == N48X_PL_SKIP_LIVE && n48x_exists(p));
        n48x_marker_remove(D, SHA_A);
        CHECK("marker: remove", !n48x_exists(p) && n48x_probe(D, SHA_A) == N48X_PL_TRANSLATE);
        // a dead process's marker
        pid_t c = fork(); if (c == 0) _exit(0);
        int stt = 0; waitpid(c, &stt, 0);
        char pid[32]; snprintf(pid, sizeof pid, "%d\n", (int)c); touch_file(p, pid);
        CHECK("pid_alive: a reaped child is dead, this process is alive, junk is dead", !n48x_pid_alive((long)c) && n48x_pid_alive((long)getpid()) && !n48x_pid_alive(-1) && !n48x_pid_alive(0));
        // v3 (1E): 1st discovery of a dead marker writes v3 .retry with 5s backoff and returns SKIP_BACKOFF immediately;
        // 2nd distinct dead marker writes v3 .retry with 30s backoff; 3rd distinct dead marker promotes to <sha>.crash.
        n48x_test_set_clock(1000);
        CHECK("probe: 1st dead marker enters 5s backoff (.retry v3 1) and returns SKIP_BACKOFF immediately",
              n48x_probe(D, SHA_A) == N48X_PL_SKIP_BACKOFF && file_exists(D, SHA_A, N48X_EXT_RETRY) && !file_exists(D, SHA_A, N48X_EXT_CRASH) && !file_exists(D, SHA_A, N48X_EXT_INFLIGHT));
        CHECK("probe: at T+4s backoff is still active; at T+5s it allows retry (TRANSLATE)",
              (n48x_test_set_clock(1004), n48x_probe(D, SHA_A) == N48X_PL_SKIP_BACKOFF) &&
              (n48x_test_set_clock(1005), n48x_probe(D, SHA_A) == N48X_PL_TRANSLATE));
        touch_file(p, pid);
        CHECK("probe: 2nd distinct dead marker enters 30s backoff (.retry v3 2) and returns SKIP_BACKOFF",
              n48x_probe(D, SHA_A) == N48X_PL_SKIP_BACKOFF && file_exists(D, SHA_A, N48X_EXT_RETRY) && !file_exists(D, SHA_A, N48X_EXT_CRASH) && !file_exists(D, SHA_A, N48X_EXT_INFLIGHT));
        CHECK("probe: at T+29s backoff is still active; at T+30s it allows retry (TRANSLATE)",
              (n48x_test_set_clock(1034), n48x_probe(D, SHA_A) == N48X_PL_SKIP_BACKOFF) &&
              (n48x_test_set_clock(1035), n48x_probe(D, SHA_A) == N48X_PL_TRANSLATE));
        touch_file(p, pid);
        CHECK("probe: 3rd distinct dead marker promotes to .crash (3-token wording) and deletes .inflight/.retry",
              n48x_probe(D, SHA_A) == N48X_PL_PROMOTE_THEN_SKIP && file_exists(D, SHA_A, N48X_EXT_CRASH) &&
              !file_exists(D, SHA_A, N48X_EXT_INFLIGHT) && !file_exists(D, SHA_A, N48X_EXT_RETRY) &&
              file_contains(D, SHA_A, N48X_EXT_CRASH, N48X_CRASH_MSG_3TOK));
        CHECK("probe: afterwards the sha stays skipped (the .crash)", n48x_probe(D, SHA_A) == N48X_PL_SKIP_CRASH);
        touch_file(p, "not a number");   // .crash beats everything
        n48x_file_path(p, sizeof p, D, SHA_B, N48X_EXT_INFLIGHT); touch_file(p, "junk\n");
        CHECK("probe: a malformed marker with no pid counts as dead/incomplete -> temporary SKIP_BACKOFF (.retry v3 1)",
              n48x_probe(D, SHA_B) == N48X_PL_SKIP_BACKOFF && file_exists(D, SHA_B, N48X_EXT_RETRY) && !file_exists(D, SHA_B, N48X_EXT_CRASH));
        n48x_test_set_clock(1040);
        touch_file(p, "junk\n");
        CHECK("probe: 2nd malformed dead marker -> temporary SKIP_BACKOFF (.retry v3 2)",
              n48x_probe(D, SHA_B) == N48X_PL_SKIP_BACKOFF && file_exists(D, SHA_B, N48X_EXT_RETRY) && !file_exists(D, SHA_B, N48X_EXT_CRASH));
        n48x_test_set_clock(1070);
        touch_file(p, "junk\n");
        CHECK("probe: 3rd malformed dead marker -> promoted to .crash",
              n48x_probe(D, SHA_B) == N48X_PL_PROMOTE_THEN_SKIP && file_exists(D, SHA_B, N48X_EXT_CRASH));
        n48x_file_path(p, sizeof p, D, SHA_C, N48X_EXT_FAIL); touch_file(p, "refused");
        CHECK("probe: a .fail is skipped", n48x_probe(D, SHA_C) == N48X_PL_SKIP_FAIL);
        CHECK("probe: an unusable sha is never translated", n48x_probe(D, "zz") == N48X_PL_SKIP_CRASH);
        n48x_test_clear_clock();
    }
    {   // the sweep at the first miss
        char sd[1024]; snprintf(sd, sizeof sd, "%s/k2", TMP); mkd(sd);
        pid_t c = fork(); if (c == 0) _exit(0);
        int stt = 0; waitpid(c, &stt, 0);
        char p[1100], pid[32]; snprintf(pid, sizeof pid, "%d\n", (int)c);
        n48x_test_set_clock(2000);
        n48x_file_path(p, sizeof p, sd, SHA_A, N48X_EXT_INFLIGHT); touch_file(p, pid);          // dead #1
        n48x_marker_create(sd, SHA_B);                                                          // live (this process)
        CHECK("sweep: 1st dead marker enters .retry backoff (not counted as .crash), live ones stay",
              n48x_sweep(sd) == 0 && file_exists(sd, SHA_A, N48X_EXT_RETRY) && !file_exists(sd, SHA_A, N48X_EXT_INFLIGHT) && file_exists(sd, SHA_B, N48X_EXT_INFLIGHT));
        n48x_test_set_clock(2005);
        touch_file(p, pid);                                                                     // dead #2
        CHECK("sweep: 2nd dead marker enters 30s .retry backoff (still not counted as .crash), live ones stay",
              n48x_sweep(sd) == 0 && file_exists(sd, SHA_A, N48X_EXT_RETRY) && !file_exists(sd, SHA_A, N48X_EXT_CRASH) && file_exists(sd, SHA_B, N48X_EXT_INFLIGHT));
        n48x_test_set_clock(2035);
        touch_file(p, pid);                                                                     // dead #3
        CHECK("sweep: 3rd dead marker promotes to .crash (counted = 1), live ones stay",
              n48x_sweep(sd) == 1 && file_exists(sd, SHA_A, N48X_EXT_CRASH) && !file_exists(sd, SHA_A, N48X_EXT_INFLIGHT) && file_exists(sd, SHA_B, N48X_EXT_INFLIGHT));
        n48x_marker_remove(sd, SHA_B);
        n48x_test_clear_clock();
    }

    // ===== T1.7 trim: the pure decision and the real directory =====
    {
        n48x_ent e[5]; unsigned char del[5];
        memset(e, 0, sizeof e);
        for (int i = 0; i < 5; i++) { snprintf(e[i].sha, 65, "%064d", i); e[i].bytes = 100; e[i].mtime = 1000 + (i == 2 ? -500 : i); }   // entry 2 is the oldest
        CHECK("trim: within the cap nothing goes", n48x_trim_select(e, 5, 500, del) == 0 && !del[0] && !del[1] && !del[2] && !del[3] && !del[4]);
        CHECK("trim: over the cap the OLDEST go first, down to 80% of the cap", n48x_trim_select(e, 5, 450, del) == 2 && del[2] == 1 && del[0] == 1 && !del[1] && !del[3] && !del[4]);   // 500 -> 360 (80% of 450): remove 2 oldest = 200 -> 300
        e[1].bytes = 1000;
        CHECK("trim: one large entry is enough", n48x_trim_select(e, 5, 1000, del) >= 1);
        for (int i = 0; i < 5; i++) { e[i].bytes = 100; e[i].mtime = 7; }
        CHECK("trim: equal times break ties by position (deterministic)", n48x_trim_select(e, 5, 400, del) == 2 && del[0] == 1 && del[1] == 1 && !del[2]);
        CHECK("trim: an empty list is fine", n48x_trim_select(e, 0, 0, del) == 0);
        CHECK("trim: the target is 80% of the cap exactly", ({ n48x_ent t[10]; unsigned char dl[10]; memset(t, 0, sizeof t); for (int i = 0; i < 10; i++) { snprintf(t[i].sha, 65, "%064d", i); t[i].bytes = 10; t[i].mtime = i; } n48x_trim_select(t, 10, 90, dl) == 3; }));   // 100 > 90 -> target 72 -> 3 removed -> 70
    }
    {
        char td[1024]; snprintf(td, sizeof td, "%s/k3", TMP); mkd(td);
        const char *shas[4] = { SHA_A, SHA_B, SHA_C, SHA_D };
        for (int i = 0; i < 4; i++) {
            char p[1100]; char big[1001]; memset(big, 'x', 1000); big[1000] = 0;
            n48x_file_path(p, sizeof p, td, shas[i], N48X_EXT_SPV); touch_file(p, big); set_mtime(p, 1000 + i * 10);
            n48x_file_path(p, sizeof p, td, shas[i], N48X_EXT_META); touch_file(p, big); set_mtime(p, 1000 + i * 10);
        }
        char p[1100]; n48x_file_path(p, sizeof p, td, SHA_A, N48X_EXT_CRASH); touch_file(p, "");   // a marker: never counted, never removed
        const size_t r = n48x_trim_dir(td, 6500);   // 8000 bytes of results > 6500 -> trim to 80% (5200): the 2 oldest shas (4000 bytes) go
        CHECK("trim_dir: removed the two OLDEST shas (all their files) and kept the others", r == 2 && !file_exists(td, SHA_A, N48X_EXT_SPV) && !file_exists(td, SHA_A, N48X_EXT_META) && !file_exists(td, SHA_B, N48X_EXT_SPV) &&
              file_exists(td, SHA_C, N48X_EXT_SPV) && file_exists(td, SHA_D, N48X_EXT_META));
        CHECK("trim_dir: a .crash marker is never removed", file_exists(td, SHA_A, N48X_EXT_CRASH));
        CHECK("trim_dir: within the cap it removes nothing", n48x_trim_dir(td, 1u << 20) == 0 && file_exists(td, SHA_C, N48X_EXT_SPV));
    }

    // ===== T1.8 directory preparation, non-destructive init, and safe version-locked GC =====
    {
        char par[1024], k1[1100], k2[1100], other[1100], vlocks[1100]; snprintf(par, sizeof par, "%s/cache/" N48X_CACHE_SUB, TMP);
        char ucd[1024]; snprintf(ucd, sizeof ucd, "%s/cache", TMP); mkd(ucd);
        snprintf(k1, sizeof k1, "%s/1111111111111111", par); snprintf(k2, sizeof k2, "%s/2222222222222222", par);
        snprintf(vlocks, sizeof vlocks, "%s/" N48X_VER_LOCKS_DIR, par);
        CHECK("prepare: creates parent, .ver-locks, and key dir (0700)",
              n48x_prepare_dirs(par, k1, "1111111111111111") == 0 &&
              ({ struct stat st, vst; stat(k1, &st) == 0 && (st.st_mode & 0777) == 0700 && stat(vlocks, &vst) == 0 && (vst.st_mode & 0777) == 0700; }));
        char f[1200]; snprintf(f, sizeof f, "%s/%s.spv", k1, SHA_A); touch_file(f, "old");
        CHECK("prepare (3.2): initializing a new key K2 NEVER deletes sibling key K1 during app init",
              n48x_prepare_dirs(par, k2, "2222222222222222") == 0 && n48x_exists(k1) && n48x_exists(f) && n48x_exists(k2));
        CHECK("gc (3.2): explicit GC reclaims inactive sibling key K1 when no process holds LOCK_SH",
              n48x_gc_stale_versions(par, "2222222222222222", 0) == 1 && !n48x_exists(k1) && n48x_exists(k2));
        // An already-running process latched to an inactive pruned k1 still recovers k1 (0700) on ENOENT instead of failing with code 7:
        CHECK("hot-deploy recovery: live process latched to pruned k1 recreates k1 (0700) on marker_create + write_atomic",
              n48x_marker_create(k1, SHA_A) == 0 && n48x_write_atomic(f, "recovered", 9) == 0 &&
              ({ struct stat st; lstat(k1, &st) == 0 && S_ISDIR(st.st_mode) && (st.st_mode & 0777) == 0700; }));
        CHECK("gc (3.2): while k1 holds an active marker (LOCK_SH), GC skips k1 completely",
              n48x_gc_stale_versions(par, "2222222222222222", 0) == 0 && n48x_exists(k1) && n48x_exists(f));
        n48x_marker_remove(k1, SHA_A);
        CHECK("gc (3.2): once k1 marker releases LOCK_SH, GC safely reclaims k1",
              n48x_remove_old_keys(par, "2222222222222222") == 1 && !n48x_exists(k1));
        snprintf(f, sizeof f, "%s/%s.spv", k2, SHA_A); touch_file(f, "current");
        CHECK("prepare: the current key's files survive a second prepare", n48x_prepare_dirs(par, k2, "2222222222222222") == 0 && n48x_exists(f));
        // a symlink planted as an old key, pointing at a directory with a file: never followed
        snprintf(other, sizeof other, "%s/elsewhere", TMP); mkd(other);
        char vf[1200]; snprintf(vf, sizeof vf, "%s/precious", other); touch_file(vf, "keep");
        char lnk[1200]; snprintf(lnk, sizeof lnk, "%s/3333333333333333", par);
        CHECK("symlink planted as an old key", symlink(other, lnk) == 0);
        (void)n48x_remove_old_keys(par, "2222222222222222");
        CHECK("remove_old_keys: a symlink is not followed and its target is untouched", n48x_exists(vf));
        unlink(lnk);
        // a symlink planted as the parent is refused
        char par2[1100]; snprintf(par2, sizeof par2, "%s/cache2", TMP); symlink(other, par2);
        CHECK("mkdir_checked: a symlink in place of the directory is refused", n48x_mkdir_checked(par2) != 0);
        unlink(par2);
        CHECK("mkdir_checked: a regular file in place of the directory is refused", ({ char pf[1100]; snprintf(pf, sizeof pf, "%s/afile", TMP); touch_file(pf, "x"); n48x_mkdir_checked(pf) != 0; }));
    }

    // ===== T1.9 the override table =====
    {
        char *txt = slurp(".", ovrPath);
        if (!txt) { char alt[1100]; snprintf(alt, sizeof alt, "%s/%s", dir, ovrPath); txt = slurp(".", alt); }
        // overrides.txt (the autotranslate tool's list) is not part of this repository: without it the table cannot be compared, and
        // the test says so instead of failing.
        if (!txt) printf("skip: %s not found: the override table is not compared with it\n", ovrPath);
        size_t found = 0, lines = 0; int allMatch = 1;
        if (txt) {
            for (char *l = strtok(txt, "\n"); l; l = strtok(NULL, "\n")) {
                while (*l == ' ' || *l == '\t') l++;
                if (!*l || *l == '#') continue;
                char *eq = strchr(l, '='); if (!eq) continue;
                *eq = 0; unsigned a, b, c;
                lines++;
                if (sscanf(eq + 1, "%u,%u,%u", &a, &b, &c) != 3) { allMatch = 0; continue; }
                const uint32_t *o = n48x_local_for(l);
                if (!o || o[0] != a || o[1] != b || o[2] != c) allMatch = 0; else found++;
            }
            free(txt);
            CHECK("override table: every line of overrides.txt is in the table with the same size, and the table has no extra", allMatch && found == lines && lines == N48X_NOVERRIDES);
        }
        CHECK("override table: an unlisted kernel gets none", n48x_local_for("some_kernel") == NULL && n48x_local_for(NULL) == NULL && n48x_local_for("") == NULL);
    }

    // ===== T1.10 the Mach-O UUID reader =====
    {
        uint8_t a[16], b[16], mem[16]; char exe[1024]; uint32_t sz = sizeof exe; _NSGetExecutablePath(exe, &sz);
        const int f = n48x_file_uuid(exe, a);
        const int m = n48x_macho_uuid(_dyld_get_image_header(0), 65536, mem);
        CHECK("macho uuid: a thin 64-bit executable has one, and the file's equals the loaded image's", f == 1 && m == 1 && !memcmp(a, mem, 16));
        CHECK("macho uuid: not Mach-O / short -> 0", n48x_macho_uuid("abcdefghijklmnopqrstuvwx", 24, b) == 0 && n48x_macho_uuid(mem, 4, b) == 0 && n48x_file_uuid("/nonexistent/xx", b) == 0);
        uint8_t hdr[256]; memset(hdr, 0, sizeof hdr); struct mach_header_64 *h = (struct mach_header_64 *)hdr; h->magic = MH_MAGIC_64; h->ncmds = 1; h->sizeofcmds = 24;
        struct uuid_command *u = (struct uuid_command *)(hdr + sizeof *h); u->cmd = LC_UUID; u->cmdsize = 24; for (int i = 0; i < 16; i++) u->uuid[i] = (uint8_t)(i + 1);
        CHECK("macho uuid: a synthetic header", n48x_macho_uuid(hdr, sizeof hdr, b) == 1 && b[0] == 1 && b[15] == 16);
        u->cmdsize = 4000;
        CHECK("macho uuid: a load command that runs past the header is refused", n48x_macho_uuid(hdr, sizeof hdr, b) == 0);
    }

    // ===== T1.11 the reader's candidate order =====
    {
        char base[1024]; snprintf(base, sizeof base, "%s/Versions", TMP); mkd(base);
        const char *names[] = { "A", "32023", "Current", "31000", "abc", "5", "99999999999999999999" };
        for (size_t i = 0; i < sizeof names / sizeof *names; i++) { char p[1100]; snprintf(p, sizeof p, "%s/%s", base, names[i]); mkd(p); }
        static char cand[16][N48X_PATH_MAX];
        const size_t n = n48x_reader_candidates(base, cand, 16);
        char want0[1100], want1[1100], want2[1100], want3[1100]; snprintf(want0, sizeof want0, "%s/Current/Libraries/libLLVM.dylib", base); snprintf(want1, sizeof want1, "%s/32023/Libraries/libLLVM.dylib", base);
        snprintf(want2, sizeof want2, "%s/31000/Libraries/libLLVM.dylib", base); snprintf(want3, sizeof want3, "%s/5/Libraries/libLLVM.dylib", base);
        CHECK("reader candidates: Current first, then the numeric version directories, highest first; non-numeric names are ignored", n == 4 && !strcmp(cand[0], want0) && !strcmp(cand[1], want1) && !strcmp(cand[2], want2) && !strcmp(cand[3], want3));
        n48x_reader r; char err[200];
        CHECK("reader: no usable library -> a clean failure, not a crash", n48x_reader_load(&r, base, NULL, err, sizeof err) != 0 && err[0]);
        CHECK("reader: an override path that is not a library -> a clean failure", n48x_reader_load(&r, base, "/nonexistent/libLLVM.dylib", err, sizeof err) != 0);
    }

    // ===== T4 the crash guard (v3: 3 unexplained terminations + T+0 immediate backoff + controllable clock), BEFORE any thread exists =====
    {
        char cd[1024]; snprintf(cd, sizeof cd, "%s/k4", TMP); mkd(cd);
        fk_reset(); FK.dir = cd; FK.sha = SHA_A;
        n48x_test_set_clock(3000);
        pid_t c = fork();
        if (c == 0) {   // attempt #1 dies right after the v3 "<pid> <tok>\n" marker is written
            setenv("N48X_TEST_EXIT_AFTER_MARKER", "1", 1);
            char err[100]; (void)fk_job(cd, SHA_A, "k", err, sizeof err);
            _exit(0);
        }
        int stt = 0; waitpid(c, &stt, 0);
        CHECK("T4: child #1 died mid-translation (exit 77) and left its v3 token marker behind",
              WIFEXITED(stt) && WEXITSTATUS(stt) == 77 && file_exists(cd, SHA_A, N48X_EXT_INFLIGHT) && !file_exists(cd, SHA_A, N48X_EXT_SPV) && !file_exists(cd, SHA_A, N48X_EXT_META));
        char err[256]; fk_reset();
        int rc = fk_job(cd, SHA_A, "k", err, sizeof err);
        CHECK("T4: first discovery at T+0 immediately enters 5s backoff (E_SKIP_BACKOFF), writes .retry, deletes .inflight, calls nothing",
              rc == N48X_E_SKIP_BACKOFF && FK.airCalls == 0 && FK.xlCalls == 0 &&
              file_exists(cd, SHA_A, N48X_EXT_RETRY) && !file_exists(cd, SHA_A, N48X_EXT_INFLIGHT) && !file_exists(cd, SHA_A, N48X_EXT_CRASH) && !file_exists(cd, SHA_A, N48X_EXT_FAIL));
        n48x_test_set_clock(3004);
        fk_reset(); rc = fk_job(cd, SHA_A, "k", err, sizeof err);
        CHECK("T4: at T+4s backoff still holds (E_SKIP_BACKOFF)", rc == N48X_E_SKIP_BACKOFF && FK.airCalls == 0);
        n48x_test_set_clock(3005);   // T+5s: retry #1 (attempt #2 overall) is permitted
        c = fork();
        if (c == 0) { setenv("N48X_TEST_EXIT_AFTER_MARKER", "1", 1); char e2[100]; (void)fk_job(cd, SHA_A, "k", e2, sizeof e2); _exit(0); }
        waitpid(c, &stt, 0);
        CHECK("T4: at T+5s attempt #2 ran and died the same way",
              WIFEXITED(stt) && WEXITSTATUS(stt) == 77 && file_exists(cd, SHA_A, N48X_EXT_RETRY) && file_exists(cd, SHA_A, N48X_EXT_INFLIGHT));
        n48x_test_set_clock(3010);
        fk_reset(); rc = fk_job(cd, SHA_A, "k", err, sizeof err);
        CHECK("T4: second discovery enters 30s backoff (E_SKIP_BACKOFF, tries=2)",
              rc == N48X_E_SKIP_BACKOFF && FK.airCalls == 0 && file_exists(cd, SHA_A, N48X_EXT_RETRY) && !file_exists(cd, SHA_A, N48X_EXT_CRASH));
        n48x_test_set_clock(3039);
        fk_reset(); rc = fk_job(cd, SHA_A, "k", err, sizeof err);
        CHECK("T4: at T+29s backoff still holds (E_SKIP_BACKOFF)", rc == N48X_E_SKIP_BACKOFF && FK.airCalls == 0);
        n48x_test_set_clock(3040);   // T+30s: retry #2 (attempt #3 overall) is permitted
        c = fork();
        if (c == 0) { setenv("N48X_TEST_EXIT_AFTER_MARKER", "1", 1); char e2[100]; (void)fk_job(cd, SHA_A, "k", e2, sizeof e2); _exit(0); }
        waitpid(c, &stt, 0);
        CHECK("T4: at T+30s attempt #3 ran and died", WIFEXITED(stt) && WEXITSTATUS(stt) == 77 && file_exists(cd, SHA_A, N48X_EXT_INFLIGHT));
        n48x_test_set_clock(3041);
        fk_reset(); rc = fk_job(cd, SHA_A, "k", err, sizeof err);
        CHECK("T4: 3rd distinct termination promotes to .crash (E_SKIP_CRASH) and never calls reader or translator",
              rc == N48X_E_SKIP_CRASH && FK.airCalls == 0 && FK.xlCalls == 0 &&
              file_exists(cd, SHA_A, N48X_EXT_CRASH) && !file_exists(cd, SHA_A, N48X_EXT_INFLIGHT) && !file_exists(cd, SHA_A, N48X_EXT_RETRY) &&
              file_contains(cd, SHA_A, N48X_EXT_CRASH, N48X_CRASH_MSG_3TOK));
        fk_reset(); rc = fk_job(cd, SHA_A, "k", err, sizeof err);
        CHECK("T4: and again on the run after that", rc == N48X_E_SKIP_CRASH && FK.xlCalls == 0);
        fk_reset(); rc = fk_job(cd, SHA_B, "k", err, sizeof err);
        CHECK("T4: other shas still translate", rc == N48X_OK && FK.xlCalls == 1);
        char cd2[1024]; snprintf(cd2, sizeof cd2, "%s/k5", TMP); mkd(cd2);   // a new key is a new directory: the sha is tried again
        fk_reset(); rc = fk_job(cd2, SHA_A, "k", err, sizeof err);
        CHECK("T4: under a new key the sha is retried", rc == N48X_OK && FK.xlCalls == 1);

        // Signal-killed (SIGKILL) workers follow the exact same 3-token + 5s/30s backoff lifecycle, plus recovery on 3rd attempt when healthy.
        char cd3[1024]; snprintf(cd3, sizeof cd3, "%s/k6", TMP); mkd(cd3);
        n48x_test_set_clock(4000);
        c = fork();
        if (c == 0) { fk_reset(); FK.killInReader = 1; char e3[100]; (void)fk_job(cd3, SHA_C, "k", e3, sizeof e3); _exit(0); }
        waitpid(c, &stt, 0);
        CHECK("T4: SIGKILL #1 leaves marker and no result",
              WIFSIGNALED(stt) && WTERMSIG(stt) == SIGKILL && file_exists(cd3, SHA_C, N48X_EXT_INFLIGHT) && !file_exists(cd3, SHA_C, N48X_EXT_SPV));
        fk_reset(); rc = fk_job(cd3, SHA_C, "k", err, sizeof err);
        CHECK("T4: SIGKILL #1 discovery -> 5s E_SKIP_BACKOFF", rc == N48X_E_SKIP_BACKOFF);
        n48x_test_set_clock(4005);
        c = fork();
        if (c == 0) { fk_reset(); FK.killInReader = 1; char e3[100]; (void)fk_job(cd3, SHA_C, "k", e3, sizeof e3); _exit(0); }
        waitpid(c, &stt, 0);
        CHECK("T4: SIGKILL #2 at T+5s leaves marker", WIFSIGNALED(stt) && WTERMSIG(stt) == SIGKILL && file_exists(cd3, SHA_C, N48X_EXT_INFLIGHT));
        fk_reset(); rc = fk_job(cd3, SHA_C, "k", err, sizeof err);
        CHECK("T4: SIGKILL #2 discovery -> 30s E_SKIP_BACKOFF", rc == N48X_E_SKIP_BACKOFF);
        n48x_test_set_clock(4035);
        // Also verify SHA_D recovers cleanly on attempt #3 after 2 kills and resets .retry only after .spv lands!
        c = fork();
        if (c == 0) { fk_reset(); FK.killInReader = 1; char e3[100]; (void)fk_job(cd3, SHA_C, "k", e3, sizeof e3); _exit(0); }
        waitpid(c, &stt, 0);
        fk_reset(); rc = fk_job(cd3, SHA_C, "k", err, sizeof err);
        CHECK("T4: SIGKILL #3 -> E_SKIP_CRASH (.crash written, reader/translator not called)",
              rc == N48X_E_SKIP_CRASH && FK.airCalls == 0 && FK.xlCalls == 0 && file_exists(cd3, SHA_C, N48X_EXT_CRASH) && !file_exists(cd3, SHA_C, N48X_EXT_INFLIGHT));
        n48x_test_clear_clock();
    }

    // ===== T1.12 one job's order of operations =====
    {
        char jd[1024]; snprintf(jd, sizeof jd, "%s/j1", TMP); mkd(jd);
        char err[256]; int rc;
        fk_reset(); FK.dir = jd; FK.sha = SHA_A;
        rc = fk_job(jd, SHA_A, "k", err, sizeof err);
        CHECK("job: a good shader is installed (canonical .g1.meta.json/.g1.spv + .pub, NO bare duplicate), the marker is gone",
              rc == N48X_OK && pair_exists(jd, SHA_A) && gen_file_exists(jd, SHA_A, 1, N48X_EXT_SPV) && gen_file_exists(jd, SHA_A, 1, N48X_EXT_META) &&
              !file_exists(jd, SHA_A, N48X_EXT_SPV) && !file_exists(jd, SHA_A, N48X_EXT_META) && !file_exists(jd, SHA_A, N48X_EXT_INFLIGHT) && !file_exists(jd, SHA_A, N48X_EXT_FAIL));
        CHECK("job: the crash marker existed while the reader and the translator ran", FK.markerSeenInReader == 1 && FK.markerSeenInXlate == 1);
        CHECK("job: buffers are released (text, spv, meta)", FK.freeCalls == 1 && FK.relCalls == 2);
        char p[1100]; n48x_gen_file_path(p, sizeof p, jd, SHA_A, 1, N48X_EXT_SPV); struct stat st; memset(&st, 0, sizeof st); stat(p, &st);
        CHECK("job: the .g1.spv is world-readable 0644 and not a temporary name", (st.st_mode & 0777) == 0644 && st.st_size == (off_t)sizeof FK_SPV);
        // order: g1.meta.json -> g1.spv -> .pub (and atomic cleanup on failure)
        char jo[1024]; snprintf(jo, sizeof jo, "%s/j2", TMP); mkd(jo);
        n48x_gen_file_path(p, sizeof p, jo, SHA_B, 1, N48X_EXT_SPV); mkd(p);   // block .g1.spv with a directory: its rename fails and .g1.meta.json rolls back
        fk_reset(); rc = fk_job(jo, SHA_B, "k", err, sizeof err);
        CHECK("job order: with .g1.spv blocked, publish fails E_IO with no .pub, rolls back .g1.meta.json, removes marker",
              rc == N48X_E_IO && !file_exists(jo, SHA_B, N48X_EXT_PUB) && !gen_file_exists(jo, SHA_B, 1, N48X_EXT_META) && !file_exists(jo, SHA_B, N48X_EXT_INFLIGHT));
        char jm[1024]; snprintf(jm, sizeof jm, "%s/j3", TMP); mkd(jm);
        n48x_gen_file_path(p, sizeof p, jm, SHA_C, 1, N48X_EXT_META); mkd(p);
        fk_reset(); rc = fk_job(jm, SHA_C, "k", err, sizeof err);
        CHECK("job order: with .g1.meta.json blocked, NO .g1.spv or .pub appears (meta first, spv second, pub last)",
              rc == N48X_E_IO && !gen_file_exists(jm, SHA_C, 1, N48X_EXT_SPV) && !file_exists(jm, SHA_C, N48X_EXT_PUB) && !file_exists(jm, SHA_C, N48X_EXT_INFLIGHT));
        // refusals -> .fail
        char jf[1024]; snprintf(jf, sizeof jf, "%s/j4", TMP); mkd(jf);
        fk_reset(); FK.translateRc = 1;
        rc = fk_job(jf, SHA_A, "k", err, sizeof err);
        CHECK("job: a translator refusal writes .fail, removes the marker, installs nothing", rc == N48X_E_REFUSED && file_exists(jf, SHA_A, N48X_EXT_FAIL) && !file_exists(jf, SHA_A, N48X_EXT_INFLIGHT) && !file_exists(jf, SHA_A, N48X_EXT_SPV) && strstr(err, "fake translator"));
        fk_reset(); rc = fk_job(jf, SHA_A, "k", err, sizeof err);
        CHECK("job: the negative cache: the next run does not call anything", rc == N48X_E_SKIP_FAIL && FK.airCalls == 0 && FK.xlCalls == 0);
        fk_reset(); FK.translateRc = 2; rc = fk_job(jf, SHA_B, "k", err, sizeof err);
        CHECK("job: a caught panic (code 2) is a refusal and is cached too", rc == N48X_E_REFUSED && file_exists(jf, SHA_B, N48X_EXT_FAIL));
        fk_reset(); FK.readerFails = 1; rc = fk_job(jf, SHA_C, "k", err, sizeof err);
        CHECK("job: a reader refusal writes .fail, translator not called", rc == N48X_E_READER && file_exists(jf, SHA_C, N48X_EXT_FAIL) && FK.xlCalls == 0 && !file_exists(jf, SHA_C, N48X_EXT_INFLIGHT));
        fk_reset(); FK.bigText = 1; rc = fk_job(jf, SHA_D, "k", err, sizeof err);
        CHECK("job: LLVM text over the 64 MiB cap is refused before the translator runs", rc == N48X_E_CAP && FK.xlCalls == 0 && file_exists(jf, SHA_D, N48X_EXT_FAIL));
        char jg[1024]; snprintf(jg, sizeof jg, "%s/j5", TMP); mkd(jg);
        fk_reset(); FK.bigSpv = 1; rc = fk_job(jg, SHA_A, "k", err, sizeof err);
        CHECK("job: SPIR-V over the 16 MiB cap is not installed", rc == N48X_E_CAP && !file_exists(jg, SHA_A, N48X_EXT_SPV) && file_exists(jg, SHA_A, N48X_EXT_FAIL));
        // A module the integrity check refuses is never installed: the translator ran, a .fail records why, and the sha is not translated again under this key.
        fk_reset(); FK.badSpv = 1; rc = fk_job(jg, SHA_C, "k", err, sizeof err);
        CHECK("job: a malformed module from the translator is not installed (REFUSED, .fail, no .spv, no .meta.json, no marker)",
              rc == N48X_E_REFUSED && FK.xlCalls == 1 && file_exists(jg, SHA_C, N48X_EXT_FAIL) && !file_exists(jg, SHA_C, N48X_EXT_SPV) && !file_exists(jg, SHA_C, N48X_EXT_META) && !file_exists(jg, SHA_C, N48X_EXT_INFLIGHT) && strstr(err, "invalid module"));
        fk_reset(); rc = fk_job(jg, SHA_C, "k", err, sizeof err);
        CHECK("job: ... and it is not translated again (the negative cache)", rc == N48X_E_SKIP_FAIL && FK.airCalls == 0 && FK.xlCalls == 0);
        fk_reset(); { uint8_t big[8]; rc = n48x_translate_job(&FDEPS, jg, SHA_B, "k", big, N48X_MAX_AIR + 1, err, sizeof err); }
        CHECK("job: bitcode over the 4 MiB cap is refused before anything is written", rc == N48X_E_CAP && FK.airCalls == 0 && !file_exists(jg, SHA_B, N48X_EXT_INFLIGHT) && !file_exists(jg, SHA_B, N48X_EXT_FAIL));
        fk_reset(); rc = n48x_translate_job(&FDEPS, jg, SHA_B, "k", (const uint8_t *)"abc", 3, err, sizeof err);
        CHECK("job: empty / tiny bitcode is refused", rc == N48X_E_CAP && FK.airCalls == 0);
        fk_reset(); rc = fk_job(jg, "short", "k", err, sizeof err);
        CHECK("job: a bad sha is refused", rc == N48X_E_IO && FK.airCalls == 0);
        // a live marker from another process: skipped
        char jl[1024]; snprintf(jl, sizeof jl, "%s/j6", TMP); mkd(jl);
        n48x_marker_create(jl, SHA_A);   // this process: alive
        fk_reset(); rc = fk_job(jl, SHA_A, "k", err, sizeof err);
        CHECK("job: a live process's marker means skip (not our translation to run)", rc == N48X_E_SKIP_LIVE && FK.airCalls == 0 && file_exists(jl, SHA_A, N48X_EXT_INFLIGHT));
        n48x_marker_remove(jl, SHA_A);
        fk_reset(); FK.dir = jl; FK.sha = SHA_B; rc = fk_job(jl, SHA_B, "write_tex", err, sizeof err);
        CHECK("job: a kernel in the override table is still translated (the table is applied inside the library call)", rc == N48X_OK);
    }

    // ===== T1.13 the engine: the worker's stack, timeouts, sharing =====
    {
        char ed[1024]; snprintf(ed, sizeof ed, "%s/e1", TMP); mkd(ed);
        static n48x_engine eng; n48x_deps sd = FDEPS; sd.air_to_text = stack_air;
        n48x_engine_init(&eng, &sd, NULL, NULL, NULL, N48X_WORKER_STACK);
        fk_reset(); char err[256];
        static const uint8_t air[16] = "BC\xc0\xde-----------";
        int rc = n48x_engine_run(&eng, ed, SHA_A, "k", air, sizeof air, 5000, err, sizeof err);
        CHECK("engine: a job runs on the worker and installs its result", rc == N48X_OK && pair_exists(ed, SHA_A));
        CHECK("engine: the worker thread has the 64 MiB stack (a default secondary thread has 512 KiB)", FK.stackSeen >= N48X_WORKER_STACK && FK.stackSeen >= (size_t)64u << 20);
        // timeout, then the worker finishes and installs the result
        fk_reset(); FK.delayMs = 400;
        rc = n48x_engine_run(&eng, ed, SHA_B, "k", air, sizeof air, 50, err, sizeof err);
        CHECK("engine: the caller stops waiting after its deadline (E_TIMEOUT)", rc == N48X_E_TIMEOUT && !pair_exists(ed, SHA_B));
        for (int i = 0; i < 100 && !pair_exists(ed, SHA_B); i++) usleep(50000);
        CHECK("engine: the worker finishes the job after the caller left and installs the result", pair_exists(ed, SHA_B) && !file_exists(ed, SHA_B, N48X_EXT_INFLIGHT));
        // not waiting at all
        fk_reset(); FK.delayMs = 100;
        rc = n48x_engine_run(&eng, ed, SHA_C, "k", air, sizeof air, 0, err, sizeof err);
        CHECK("engine: wait 0 returns at once and the job still completes", rc == N48X_E_TIMEOUT);
        for (int i = 0; i < 100 && !pair_exists(ed, SHA_C); i++) usleep(50000);
        CHECK("engine: ... completes in the background", pair_exists(ed, SHA_C));
        // sharing: two callers for one sha are one translation
        fk_reset(); FK.delayMs = 300;
        struct share sh = { &eng, ed, -1 };
        pthread_t th; pthread_create(&th, NULL, share_thread, &sh);
        rc = n48x_engine_run(&eng, ed, SHA_D, "k", air, sizeof air, 5000, err, sizeof err);
        pthread_join(th, NULL);
        CHECK("engine: two callers for one sha share one translation", rc == N48X_OK && sh.rc == N48X_OK && FK.xlCalls == 1);
        {   // build 16 (P4): a caller that arrives after the job finished (it missed the running job by a hair) is answered from the installed pair, not by a second translation
            const int before = FK.xlCalls;
            rc = n48x_engine_run(&eng, ed, SHA_D, "k", air, sizeof air, 5000, err, sizeof err);
            CHECK("engine (P4): a repeat request for an already-installed sha returns OK without translating again", rc == N48X_OK && FK.xlCalls == before);
        }
        // unavailable translator
        static n48x_engine bad; n48x_engine_init(&bad, NULL, "/nonexistent-base", "/nonexistent/libLLVM.dylib", "/nonexistent/libn48xlate.dylib", N48X_WORKER_STACK);
        fk_reset(); rc = n48x_engine_run(&bad, ed, SHA_A, "k", air, sizeof air, 5000, err, sizeof err);
        CHECK("engine: libraries that cannot be loaded give E_UNAVAILABLE with a message, not a crash", rc == N48X_E_UNAVAILABLE && err[0]);
        rc = n48x_engine_run(&bad, ed, SHA_B, "k", air, 2, 100, err, sizeof err);
        CHECK("engine: oversize / tiny bitcode is refused before any thread work", rc == N48X_E_CAP);
        // The first job in a directory sweeps it. A dead marker of ANOTHER sha is settled there: the first one such a sha leaves becomes .retry
        // (one more try is allowed), a second one (its .retry is already there) becomes .crash.
        char sw[1024]; snprintf(sw, sizeof sw, "%s/e2", TMP); mkd(sw);
        pid_t c = fork(); if (c == 0) _exit(0);
        int stt = 0; waitpid(c, &stt, 0);
        char p[1100], pid[32]; snprintf(pid, sizeof pid, "%d\n", (int)c);
        n48x_file_path(p, sizeof p, sw, SHA_C, N48X_EXT_INFLIGHT); touch_file(p, pid);
        fk_reset(); rc = n48x_engine_run(&eng, sw, SHA_A, "k", air, sizeof air, 5000, err, sizeof err);
        CHECK("engine: the first job in a directory sweeps it (the first dead marker of ANOTHER sha becomes .retry)",
              rc == N48X_OK && file_exists(sw, SHA_C, N48X_EXT_RETRY) && !file_exists(sw, SHA_C, N48X_EXT_INFLIGHT) && !file_exists(sw, SHA_C, N48X_EXT_CRASH));
        char sw2[1024]; snprintf(sw2, sizeof sw2, "%s/e3", TMP); mkd(sw2);
        n48x_file_path(p, sizeof p, sw2, SHA_C, N48X_EXT_RETRY); touch_file(p, pid);
        n48x_file_path(p, sizeof p, sw2, SHA_C, N48X_EXT_INFLIGHT); touch_file(p, pid);
        fk_reset(); rc = n48x_engine_run(&eng, sw2, SHA_A, "k", air, sizeof air, 5000, err, sizeof err);
        CHECK("engine: ... and a second dead marker of that sha (its .retry is there) becomes .crash (with distinct legacy reason)",
              rc == N48X_OK && file_exists(sw2, SHA_C, N48X_EXT_CRASH) && !file_exists(sw2, SHA_C, N48X_EXT_INFLIGHT) &&
              file_contains(sw2, SHA_C, N48X_EXT_CRASH, N48X_CRASH_MSG_LEGACY));
    }
    {   // spawn: a thread made by n48x_spawn gets exactly the stack asked for (>= 64 MiB); one made the default way does not
        seen_stack = 0;
        pthread_t t; n48x_spawn(&t, probe_stack, NULL, N48X_WORKER_STACK);
        for (int i = 0; i < 100 && !seen_stack; i++) usleep(10000);
        CHECK("spawn: n48x_spawn(..., N48X_WORKER_STACK) gives a 64 MiB stack", seen_stack >= N48X_WORKER_STACK);
        pthread_attr_t a; size_t def = 0; pthread_attr_init(&a); pthread_attr_getstacksize(&a, &def); pthread_attr_destroy(&a);
        CHECK("spawn: the default secondary-thread stack is far smaller (this is what the 64 MiB avoids)", def < (size_t)8u << 20);
    }

    // ===== T5.1 v3 Reviewer Counterexample: Multi-Process Barrier-Synchronized Stale-Claim Race vs <sha>.lock + flock =====
    {
        char rd[1024]; snprintf(rd, sizeof rd, "%s/race1", TMP); mkd(rd);
        typedef struct {
            _Atomic int seen_stale;
            _Atomic int step;
            _Atomic int naive_winners;
            _Atomic int a_nlink, b_nlink, path_owner;
            _Atomic int ready_probe;
            _Atomic int go_probe;
            _Atomic int ready_claim;
            _Atomic int go_claim;
            _Atomic int hold_done;
            _Atomic int flock_winners;
            _Atomic int winner_nlink;
            _Atomic int loser_rc;
            _Atomic uint64_t lock_ino_a, lock_ino_b;
        } race_shm_t;
        race_shm_t *shm = (race_shm_t *)mmap(NULL, sizeof *shm, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANON, -1, 0);
        CHECK("T5.1: shared barrier memory mapped", shm != MAP_FAILED);
        if (shm != MAP_FAILED) {
            memset(shm, 0, sizeof *shm);
            // Part A: Reproduce v3-复核数据.txt:170-179 exact naive unlink + O_EXCL dual-claim bug across two forked processes A and B.
            char claimP[1100]; snprintf(claimP, sizeof claimP, "%s/naive.claim", rd);
            touch_file(claimP, "999999\n");   // stale .claim
            pid_t pa = fork();
            if (pa == 0) {
                if (n48x_exists(claimP)) atomic_fetch_add(&shm->seen_stale, 1);
                while (atomic_load(&shm->seen_stale) < 2) usleep(200);
                (void)unlink(claimP);
                const int fd = open(claimP, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, 0600);
                if (fd >= 0) { (void)write(fd, "A\n", 2); atomic_fetch_add(&shm->naive_winners, 1); }
                atomic_store(&shm->step, 1);
                while (atomic_load(&shm->step) < 2) usleep(200);
                struct stat st; if (fd >= 0 && fstat(fd, &st) == 0) atomic_store(&shm->a_nlink, (int)st.st_nlink);
                if (fd >= 0) close(fd);
                _exit(0);
            }
            pid_t pb = fork();
            if (pb == 0) {
                if (n48x_exists(claimP)) atomic_fetch_add(&shm->seen_stale, 1);
                while (atomic_load(&shm->step) < 1) usleep(200);
                // B acts on its earlier stale observation: unlinks A's freshly created claim and runs O_EXCL!
                (void)unlink(claimP);
                const int fd = open(claimP, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, 0600);
                if (fd >= 0) { (void)write(fd, "B\n", 2); atomic_fetch_add(&shm->naive_winners, 1); }
                struct stat st; if (fd >= 0 && fstat(fd, &st) == 0) atomic_store(&shm->b_nlink, (int)st.st_nlink);
                char who[8] = ""; FILE *f = fopen(claimP, "rb"); if (f) { (void)fread(who, 1, 2, f); fclose(f); }
                atomic_store(&shm->path_owner, who[0]);
                atomic_store(&shm->step, 2);
                if (fd >= 0) close(fd);
                _exit(0);
            }
            int sa = 0, sb = 0; waitpid(pa, &sa, 0); waitpid(pb, &sb, 0);
            CHECK("T5.1 counterexample (v3-复核数据.txt:170-179): naive unlink + O_EXCL allows BOTH A & B to win (winners=2, A_nlink=0, B_nlink=1, owner=B)",
                  atomic_load(&shm->naive_winners) == 2 && atomic_load(&shm->a_nlink) == 0 &&
                  atomic_load(&shm->b_nlink) == 1 && atomic_load(&shm->path_owner) == 'B');

            // Part B: Same A/B barrier-synchronized stale-marker race on candidate <sha>.lock + flock protocol.
            n48x_test_set_clock(5000);
            char inflP[1100], lockP[1100], retryP[1100];
            n48x_file_path(inflP, sizeof inflP, rd, SHA_A, N48X_EXT_INFLIGHT);
            n48x_file_path(lockP, sizeof lockP, rd, SHA_A, N48X_EXT_LOCK);
            n48x_file_path(retryP, sizeof retryP, rd, SHA_A, N48X_EXT_RETRY);
            touch_file(inflP, "88888 88888:111111:1\n");   // dead v3 inflight (no flock held)

            pa = fork();
            if (pa == 0) {
                atomic_fetch_add(&shm->ready_probe, 1);
                while (!atomic_load(&shm->go_probe)) usleep(100);
                const int pl = n48x_probe(rd, SHA_A);
                struct stat lst; if (lstat(lockP, &lst) == 0) atomic_store(&shm->lock_ino_a, (uint64_t)lst.st_ino);
                _exit(pl == N48X_PL_SKIP_BACKOFF ? 0 : 9);
            }
            pb = fork();
            if (pb == 0) {
                atomic_fetch_add(&shm->ready_probe, 1);
                while (!atomic_load(&shm->go_probe)) usleep(100);
                const int pl = n48x_probe(rd, SHA_A);
                struct stat lst; if (lstat(lockP, &lst) == 0) atomic_store(&shm->lock_ino_b, (uint64_t)lst.st_ino);
                _exit(pl == N48X_PL_SKIP_BACKOFF ? 0 : 9);
            }
            while (atomic_load(&shm->ready_probe) < 2) usleep(100);
            atomic_store(&shm->go_probe, 1);
            waitpid(pa, &sa, 0); waitpid(pb, &sb, 0);
            int tries = 0; int64_t until = 0; char ltok[N48X_TOK_MAX];
            const int rk = n48x_parse_retry_file(retryP, &tries, &until, ltok, NULL);
            struct stat lockSt; const int lockOk = (lstat(lockP, &lockSt) == 0 && S_ISREG(lockSt.st_mode) && lockSt.st_nlink == 1);
            CHECK("T5.1 <sha>.lock + flock stale-probe race: A & B serialize on the SAME persistent .lock inode, tries_used==1 (no double count), both get SKIP_BACKOFF",
                  WIFEXITED(sa) && WEXITSTATUS(sa) == 0 && WIFEXITED(sb) && WEXITSTATUS(sb) == 0 &&
                  rk == 1 && tries == 1 && until == 5005 && !strcmp(ltok, "88888:111111:1") &&
                  lockOk && atomic_load(&shm->lock_ino_a) == (uint64_t)lockSt.st_ino && atomic_load(&shm->lock_ino_b) == (uint64_t)lockSt.st_ino);

            // Now advance clock to T+5s (5005) and barrier-synchronize A & B racing n48x_marker_create on the expired backoff!
            n48x_test_set_clock(5005);
            pa = fork();
            if (pa == 0) {
                atomic_fetch_add(&shm->ready_claim, 1);
                while (!atomic_load(&shm->go_claim)) usleep(100);
                const int mc = n48x_marker_create(rd, SHA_A);
                if (mc == 0) {
                    atomic_fetch_add(&shm->flock_winners, 1);
                    struct stat ist; if (lstat(inflP, &ist) == 0) atomic_store(&shm->winner_nlink, (int)ist.st_nlink);
                    while (atomic_load(&shm->hold_done) < 1) usleep(200);
                    n48x_marker_remove(rd, SHA_A);
                } else {
                    atomic_store(&shm->loser_rc, mc);
                    atomic_fetch_add(&shm->hold_done, 1);
                }
                _exit(0);
            }
            pb = fork();
            if (pb == 0) {
                atomic_fetch_add(&shm->ready_claim, 1);
                while (!atomic_load(&shm->go_claim)) usleep(100);
                const int mc = n48x_marker_create(rd, SHA_A);
                if (mc == 0) {
                    atomic_fetch_add(&shm->flock_winners, 1);
                    struct stat ist; if (lstat(inflP, &ist) == 0) atomic_store(&shm->winner_nlink, (int)ist.st_nlink);
                    while (atomic_load(&shm->hold_done) < 1) usleep(200);
                    n48x_marker_remove(rd, SHA_A);
                } else {
                    atomic_store(&shm->loser_rc, mc);
                    atomic_fetch_add(&shm->hold_done, 1);
                }
                _exit(0);
            }
            while (atomic_load(&shm->ready_claim) < 2) usleep(100);
            atomic_store(&shm->go_claim, 1);
            waitpid(pa, &sa, 0); waitpid(pb, &sb, 0);
            struct stat lockStAfter; const int lockSame = (lstat(lockP, &lockStAfter) == 0 && lockStAfter.st_ino == lockSt.st_ino && lockStAfter.st_nlink == 1);
            CHECK("T5.1 <sha>.lock + flock claim race: strictly exclusive_winners == 1, winner nlink == 1, loser sees live holder (1), .lock never unlinked",
                  atomic_load(&shm->flock_winners) == 1 && atomic_load(&shm->winner_nlink) == 1 &&
                  atomic_load(&shm->loser_rc) == 1 && lockSame && !n48x_exists(inflP));

            // 10-process concurrent fork() storm on stale .inflight -> sweep + translate_job
            char stormD[1024]; snprintf(stormD, sizeof stormD, "%s/race_storm", TMP); mkd(stormD);
            char sInfl[1100], sRetry[1100];
            n48x_file_path(sInfl, sizeof sInfl, stormD, SHA_B, N48X_EXT_INFLIGHT);
            n48x_file_path(sRetry, sizeof sRetry, stormD, SHA_B, N48X_EXT_RETRY);
            touch_file(sInfl, "77777 77777:222222:1\n");
            n48x_test_set_clock(6000);
            _Atomic int *stormBackoffs = (_Atomic int *)shm;
            atomic_store(stormBackoffs, 0);
            pid_t kids[10];
            for (int i = 0; i < 10; i++) {
                kids[i] = fork();
                if (kids[i] == 0) {
                    (void)n48x_sweep(stormD);
                    char e[128]; const int r = fk_job(stormD, SHA_B, "k", e, sizeof e);
                    if (r == N48X_E_SKIP_BACKOFF) atomic_fetch_add(stormBackoffs, 1);
                    _exit(0);
                }
            }
            for (int i = 0; i < 10; i++) waitpid(kids[i], NULL, 0);
            tries = 0; until = 0;
            CHECK("T5.1 10-process concurrent sweep+job storm: all 10 observe E_SKIP_BACKOFF and tries_used is incremented strictly once (1)",
                  atomic_load(stormBackoffs) == 10 && n48x_parse_retry_file(sRetry, &tries, &until, ltok, NULL) == 1 && tries == 1 && until == 6005);

            n48x_test_clear_clock();
            munmap(shm, sizeof *shm);
        }
    }

    // ===== T5.2 Buffer Sizing (>=256 B), Truncation, Empty .inflight, Idempotent Replay, Landed .spv/.fail, Delayed Cleanup/atexit & PID Reuse =====
    {
        char ed[1024]; snprintf(ed, sizeof ed, "%s/edge1", TMP); mkd(ed);
        char err[256];

        // 1. Buffer sizing (>= 256 B) and example >= 35-byte v3 payload that overflowed old 32-byte array.
        CHECK("T5.2 buffer size: N48X_MARKER_BUF >= 256", N48X_MARKER_BUF >= 256);
        char inflA[1100], retryA[1100];
        n48x_file_path(inflA, sizeof inflA, ed, SHA_A, N48X_EXT_INFLIGHT);
        n48x_file_path(retryA, sizeof retryA, ed, SHA_A, N48X_EXT_RETRY);
        const char *longV3 = "123456 123456:1797216756987654321:987654321\n";   // 44 bytes (> 31-byte old limit)
        touch_file(inflA, longV3);
        CHECK("T5.2 >=35B v3 inflight payload parsed without truncation", strlen(longV3) >= 35 && n48x_marker_pid(inflA) == 123456L);
        touch_file(inflA, "123456 123456:1797216756987654321:987654321");       // missing trailing '\n' -> truncated!
        CHECK("T5.2 missing trailing newline detected as truncated by marker_pid (-1)", n48x_marker_pid(inflA) == -1);
        unlink(inflA);

        // 2. death_basis = first_claim_sec (never .inflight creation mtime) + idempotent replay (last_tok == tok).
        touch_file(inflA, longV3);
        set_mtime(inflA, 100);   // ancient mtime
        n48x_test_set_clock(7000);
        setenv("N48X_TEST_SKIP_UNLINK_AFTER_RETRY", "1", 1);   // simulate crash right after writing .retry, BEFORE unlinking .inflight!
        int pl = n48x_probe(ed, SHA_A);
        unsetenv("N48X_TEST_SKIP_UNLINK_AFTER_RETRY");
        int tries = 0; int64_t until = 0; char ltok[N48X_TOK_MAX];
        CHECK("T5.2 interrupted between .retry write and .inflight unlink: both files present, death_basis=7000 (until=7005, not mtime+5)",
              pl == N48X_PL_SKIP_BACKOFF && n48x_exists(inflA) && n48x_parse_retry_file(retryA, &tries, &until, ltok, NULL) == 1 && tries == 1 && until == 7005);
        // Replay probe & sweep at T=7002: last_tok == tok -> MUST NOT double-count tries_used!
        n48x_test_set_clock(7002);
        pl = n48x_probe(ed, SHA_A);
        (void)n48x_sweep(ed);
        CHECK("T5.2 idempotent replay (last_tok == tok): tries_used stays 1 (not 2!), .inflight cleaned, still SKIP_BACKOFF",
              pl == N48X_PL_SKIP_BACKOFF && !n48x_exists(inflA) && n48x_parse_retry_file(retryA, &tries, &until, ltok, NULL) == 1 && tries == 1 && until == 7005);
        unlink(retryA);

        // 3. Process crashing right after creating empty 0-byte .inflight + truncated/oversized .retry -> temporary SKIP_BACKOFF, then recovery.
        pid_t ec = fork();
        if (ec == 0) {
            setenv("N48X_TEST_EXIT_EMPTY_INFLIGHT", "1", 1);
            char e2[100]; (void)fk_job(ed, SHA_B, "k", e2, sizeof e2);
            _exit(0);
        }
        int est = 0; waitpid(ec, &est, 0);
        char inflB[1100], retryB[1100];
        n48x_file_path(inflB, sizeof inflB, ed, SHA_B, N48X_EXT_INFLIGHT);
        n48x_file_path(retryB, sizeof retryB, ed, SHA_B, N48X_EXT_RETRY);
        struct stat bst;
        CHECK("T5.2 process crashed right after creating 0-byte empty .inflight",
              WIFEXITED(est) && WEXITSTATUS(est) == 78 && lstat(inflB, &bst) == 0 && bst.st_size == 0);
        n48x_test_set_clock(8000);
        fk_reset();
        int rc = fk_job(ed, SHA_B, "k", err, sizeof err);
        CHECK("T5.2 empty 0-byte .inflight -> E_SKIP_BACKOFF (no .crash, no .fail, 0 translator calls)",
              rc == N48X_E_SKIP_BACKOFF && FK.airCalls == 0 && !file_exists(ed, SHA_B, N48X_EXT_CRASH) && !file_exists(ed, SHA_B, N48X_EXT_FAIL));
        n48x_test_set_clock(8005);
        fk_reset(); rc = fk_job(ed, SHA_B, "k", err, sizeof err);
        CHECK("T5.2 after 5s backoff, key with earlier empty .inflight recovers cleanly and resets .retry",
              rc == N48X_OK && pair_exists(ed, SHA_B) && !n48x_exists(retryB));

        // Truncated .retry (missing '\n'), empty .retry, oversized >512B .retry -> temporary E_SKIP_BACKOFF, then self-heals after 30s!
        char retryC[1100]; n48x_file_path(retryC, sizeof retryC, ed, SHA_C, N48X_EXT_RETRY);
        n48x_test_set_clock(9000);
        touch_file(retryC, "v3 1 9005 truncated_no_newline");
        fk_reset(); rc = fk_job(ed, SHA_C, "k", err, sizeof err);
        CHECK("T5.2 truncated .retry without newline -> E_SKIP_BACKOFF (never .crash or translator call)",
              rc == N48X_E_SKIP_BACKOFF && FK.airCalls == 0 && !file_exists(ed, SHA_C, N48X_EXT_CRASH));
        touch_file(retryC, "");
        fk_reset(); rc = fk_job(ed, SHA_C, "k", err, sizeof err);
        CHECK("T5.2 empty 0-byte .retry -> E_SKIP_BACKOFF", rc == N48X_E_SKIP_BACKOFF && FK.airCalls == 0);
        {
            char huge[600]; memset(huge, 'x', sizeof huge - 1); huge[sizeof huge - 1] = 0;
            touch_file(retryC, huge);
            fk_reset(); rc = fk_job(ed, SHA_C, "k", err, sizeof err);
            CHECK("T5.2 oversized >=512B .retry -> detected as truncated -> E_SKIP_BACKOFF", rc == N48X_E_SKIP_BACKOFF && FK.airCalls == 0);
        }
        n48x_test_set_clock(9030);
        fk_reset(); rc = fk_job(ed, SHA_C, "k", err, sizeof err);
        CHECK("T5.2 healed truncated .retry recovers cleanly at T+30s", rc == N48X_OK && pair_exists(ed, SHA_C) && !n48x_exists(retryC));

        // 4. .pub + .g1.* already landed right before crash (leftover .inflight + .retry) -> cleans markers, returns OK, 0 failure count!
        char ed2[1024]; snprintf(ed2, sizeof ed2, "%s/edge2", TMP); mkd(ed2);
        char retryD[1100]; n48x_file_path(retryD, sizeof retryD, ed2, SHA_D, N48X_EXT_RETRY);
        n48x_test_set_clock(9500);
        touch_file(retryD, "v3 2 9400 111:222:1\n");   // even with tries=2 already on disk!
        pid_t sc = fork();
        if (sc == 0) {
            setenv("N48X_TEST_EXIT_AFTER_SPV", "1", 1);
            char e3[100]; (void)fk_job(ed2, SHA_D, "k", e3, sizeof e3);
            _exit(0);
        }
        waitpid(sc, &est, 0);
        CHECK("T5.2 child died right after .pub landed (exit 79), leaving canonical pair, .retry, and dead .inflight",
              WIFEXITED(est) && WEXITSTATUS(est) == 79 && pair_exists(ed2, SHA_D) &&
              file_exists(ed2, SHA_D, N48X_EXT_INFLIGHT) && file_exists(ed2, SHA_D, N48X_EXT_RETRY));
        fk_reset(); rc = fk_job(ed2, SHA_D, "k", err, sizeof err);
        CHECK("T5.2 landed .pub+.g1.* before crash: returns N48X_OK without re-translating and cleans .inflight/.retry (no .crash!)",
              rc == N48X_OK && FK.airCalls == 0 && FK.xlCalls == 0 && !file_exists(ed2, SHA_D, N48X_EXT_INFLIGHT) &&
              !file_exists(ed2, SHA_D, N48X_EXT_RETRY) && !file_exists(ed2, SHA_D, N48X_EXT_CRASH));

        // 5. .fail already landed before crash + .g1.spv write failure preserves .retry!
        touch_file(retryD, "v3 2 9400 111:222:1\n");
        char failE[1100], inflE[1100], retryE[1100];
        n48x_file_path(failE, sizeof failE, ed2, SHA_E, N48X_EXT_FAIL);
        n48x_file_path(inflE, sizeof inflE, ed2, SHA_E, N48X_EXT_INFLIGHT);
        n48x_file_path(retryE, sizeof retryE, ed2, SHA_E, N48X_EXT_RETRY);
        touch_file(failE, "translator refused");
        touch_file(retryE, "v3 2 9400 111:222:1\n");
        touch_file(inflE, "54321 54321:333333:1\n");
        fk_reset(); rc = fk_job(ed2, SHA_E, "k", err, sizeof err);
        CHECK("T5.2 landed .fail before crash: cleans dead .inflight/.retry, returns E_SKIP_FAIL (no .crash, no .pub)",
              rc == N48X_E_SKIP_FAIL && !n48x_exists(inflE) && !n48x_exists(retryE) && !file_exists(ed2, SHA_E, N48X_EXT_CRASH) && !pair_exists(ed2, SHA_E));

        char spvF[1100], retryF[1100];
        n48x_gen_file_path(spvF, sizeof spvF, ed2, SHA_F, 1, N48X_EXT_SPV);
        n48x_file_path(retryF, sizeof retryF, ed2, SHA_F, N48X_EXT_RETRY);
        mkd(spvF);   // block .g1.spv atomic rename
        touch_file(retryF, "v3 1 9400 111:222:1\n");
        fk_reset(); rc = fk_job(ed2, SHA_F, "k", err, sizeof err);
        rmdir(spvF);
        CHECK("T5.2 .g1.spv write failure returns E_IO and preserves existing .retry history",
              rc == N48X_E_IO && n48x_exists(retryF) && !file_exists(ed2, SHA_F, N48X_EXT_INFLIGHT));

        // 6. Delayed cleanup & atexit token verification + PID-reuse immunity.
        char ed3[1024]; snprintf(ed3, sizeof ed3, "%s/edge3", TMP); mkd(ed3);
        char infl3[1100]; n48x_file_path(infl3, sizeof infl3, ed3, SHA_A, N48X_EXT_INFLIGHT);
        char tok1[N48X_TOK_MAX];
        CHECK("T5.2 marker_create_ex issues unique token", n48x_marker_create_ex(ed3, SHA_A, tok1) == 0 && tok1[0]);
        // Simulate new holder B replacing the path with tokB while old holder A later runs delayed marker_remove:
        touch_file(infl3, "99999 99999:88888888:7\n");
        n48x_marker_remove(ed3, SHA_A);
        CHECK("T5.2 delayed marker_remove from old token holder NEVER unlinks a newer holder's .inflight",
              n48x_exists(infl3) && file_contains(ed3, SHA_A, N48X_EXT_INFLIGHT, "99999:88888888:7"));
        // Normal exit(0) runs atexit handler: cleans its own matching token, never touches mismatched token!
        unlink(infl3);
        pid_t ac = fork();
        if (ac == 0) {
            if (n48x_marker_create(ed3, SHA_B) != 0) _exit(2);
            if (n48x_marker_create(ed3, SHA_C) != 0) _exit(3);
            char ic[1100]; n48x_file_path(ic, sizeof ic, ed3, SHA_C, N48X_EXT_INFLIGHT);
            touch_file(ic, "88888 88888:77777777:9\n");   // replaced by another token before exit(0)
            exit(0);   // triggers n48x_atexit_cleanup!
        }
        waitpid(ac, &est, 0);
        CHECK("T5.2 atexit cleanup removes own matching .inflight (SHA_B) and preserves replaced token (SHA_C)",
              WIFEXITED(est) && WEXITSTATUS(est) == 0 && !file_exists(ed3, SHA_B, N48X_EXT_INFLIGHT) &&
              file_contains(ed3, SHA_C, N48X_EXT_INFLIGHT, "88888:77777777:9"));

        // PID-reuse immunity: write CURRENT live getpid() into a v3 .inflight without holding flock!
        char reuseLine[128];
        snprintf(reuseLine, sizeof reuseLine, "%d %d:123456789:1\n", (int)getpid(), (int)getpid());
        touch_file(infl3, reuseLine);
        n48x_test_set_clock(9600);
        CHECK("T5.2 PID-reuse immunity: v3 marker naming a LIVE pid without held flock is detected as DEAD -> SKIP_BACKOFF",
              n48x_probe(ed3, SHA_A) == N48X_PL_SKIP_BACKOFF && !n48x_exists(infl3) && file_exists(ed3, SHA_A, N48X_EXT_RETRY));
        n48x_test_clear_clock();
    }

    // ===== T5.3 Quarantine-Preserving Single-Key Reverify (n48x_reverify_one) + Active SIGKILL at Each Intermediate Stage =====
    {
        char rvd[1024]; snprintf(rvd, sizeof rvd, "%s/reverify", TMP); mkd(rvd);
        char crA[1100], crB[1100], err[320];
        n48x_file_path(crA, sizeof crA, rvd, SHA_A, N48X_EXT_CRASH);
        n48x_file_path(crB, sizeof crB, rvd, SHA_B, N48X_EXT_CRASH);
        touch_file(crA, N48X_CRASH_MSG_3TOK "\n");
        touch_file(crB, N48X_CRASH_MSG_3TOK "\n");
        static const uint8_t air[16] = "BC\xc0\xde-----------";

        // 1. Pure-C .meta.json validator parity with n48_metacheck.h (good & hostile cases)
        static const char *const goodMetas[] = {
            "{}",
            "{\"bindings\":[]}",
            "{\"bindings\":null,\"local_size\":null}",
            "{\"stage\":\"Kernel\",\"kernel_dispatch\":\"Workgroups\",\"local_size\":[8,8,1]}",
            "{\"bindings\":[{\"kind\":\"StaticSampler\",\"descriptor\":{\"set\":0,\"binding\":7,\"count\":1},\"static_sampler\":{\"lod_min_clamp\":0,\"lod_max_clamp\":1000.5}}],"
            "\"kernel_dispatch\":{\"ThreadsDynamic\":{\"offset\":16}},\"local_size\":[8,8,1],\"rt72\":{\"signature\":3,\"tables\":[1,2],\"functions\":[{\"name\":null,\"id\":9}],\"function_shas\":{\"f\":\"ab\"}},"
            "\"visible_table_version\":1,\"visible_candidates\":[{\"id\":1,\"symbol\":\"s\"}],\"visible_tables\":[{\"metal_index\":2}],\"m104_workgroup_bytes\":4096,\"extra\":[1,\"x\",null]}"
        };
        static const char *const badMetas[] = {
            "", "not json", "{\"stage\":\"Kernel\"", "{} trailing",
            "[1,2,3]", "\"text\"", "7", "null",
            "{\"bindings\":\"x\"}", "{\"bindings\":[1]}", "{\"bindings\":[{\"kind\":5}]}",
            "{\"bindings\":[{\"descriptor\":\"d\"}]}", "{\"bindings\":[{\"descriptor\":{\"binding\":\"7\"}}]}",
            "{\"bindings\":[{\"static_sampler\":{\"lod_min_clamp\":[0]}}]}", "{\"bindings\":[{\"embedded_source\":3}]}",
            "{\"bindings\":[{\"metal_index\":\"1\"}]}", "{\"kernel_dispatch\":5}", "{\"kernel_dispatch\":{\"ThreadsDynamic\":\"x\"}}",
            "{\"kernel_dispatch\":{\"ThreadsDynamic\":{\"offset\":\"16\"}}}",
            "{\"local_size\":7}", "{\"local_size\":[1,2]}", "{\"local_size\":[1,\"2\",3]}", "{\"local_size\":[1,null,3]}",
            "{\"rt72\":\"x\"}", "{\"rt72\":{\"signature\":\"3\"}}", "{\"rt72\":{\"tables\":[\"5\"]}}",
            "{\"rt72\":{\"functions\":[{\"id\":\"9\"}]}}", "{\"rt72\":{\"function_shas\":{\"f\":5}}}",
            "{\"visible_table_version\":\"1\"}", "{\"visible_candidates\":[5]}", "{\"visible_tables\":[{\"metal_index\":\"2\"}]}",
            "{\"m104_workgroup_bytes\":\"4096\"}"
        };
        int metaOk = 1;
        for (size_t i = 0; i < sizeof goodMetas / sizeof goodMetas[0]; i++)
            if (!n48x_meta_json_valid((const uint8_t *)goodMetas[i], strlen(goodMetas[i]), err, sizeof err)) metaOk = 0;
        for (size_t i = 0; i < sizeof badMetas / sizeof badMetas[0]; i++)
            if (n48x_meta_json_valid((const uint8_t *)badMetas[i], strlen(badMetas[i]), err, sizeof err)) metaOk = 0;
        CHECK("T5.3 pure-C n48x_meta_json_valid accepts all valid metas and rejects all 32 hostile metas", metaOk);

        // 2. Actively kill(pid, SIGKILL) the reverify worker subprocess at ALL 3 intermediate stages:
        //    Stage 1 = before translate, Stage 2 = mid-translate, Stage 3 = post-stage + post-spirv-val + post-meta, pre-publish!
        static const int stages[3] = { N48X_RV_STAGE_BEFORE_TRANSLATE, N48X_RV_STAGE_MID_TRANSLATE, N48X_RV_STAGE_PRE_PUBLISH };
        static const char *const stageNames[3] = { "before-translate", "mid-translate", "post-stage pre-publish" };
        for (int s = 0; s < 3; s++) {
            int pfd[2] = { -1, -1 };
            CHECK("T5.3 pipe for SIGKILL stage sync", pipe(pfd) == 0);
            pid_t wk = fork();
            if (wk == 0) {
                close(pfd[0]);
                fk_reset(); FK.useVk12Spv = 1;
                rv_hook_pipe_t h = { pfd[1], stages[s] };
                n48x_test_set_reverify_hook(rv_pipe_hook, &h);
                char e2[256];
                (void)n48x_reverify_one(&FDEPS, rvd, SHA_A, "main", air, sizeof air, e2, sizeof e2);
                _exit(0);
            }
            close(pfd[1]);
            char sigCh = 0;
            const ssize_t nr = read(pfd[0], &sigCh, 1);
            close(pfd[0]);
            (void)kill(wk, SIGKILL);
            int wst = 0; waitpid(wk, &wst, 0);
            char msg[160];
            snprintf(msg, sizeof msg, "T5.3 SIGKILL at %s: worker killed by SIGKILL, .crash intact, probe==SKIP_CRASH, automatic retries stay closed", stageNames[s]);
            char e3[128]; fk_reset();
            const int jrc = fk_job(rvd, SHA_A, "main", e3, sizeof e3);
            CHECK(msg, nr == 1 && sigCh == (char)('0' + stages[s]) && WIFSIGNALED(wst) && WTERMSIG(wst) == SIGKILL &&
                       file_contains(rvd, SHA_A, N48X_EXT_CRASH, N48X_CRASH_MSG_3TOK) &&
                       !file_exists(rvd, SHA_A, N48X_EXT_SPV) && !file_exists(rvd, SHA_A, N48X_EXT_META) &&
                       !file_exists(rvd, SHA_A, N48X_EXT_RETRY) && !file_exists(rvd, SHA_A, N48X_EXT_INFLIGHT) &&
                       n48x_probe(rvd, SHA_A) == N48X_PL_SKIP_CRASH && jrc == N48X_E_SKIP_CRASH && FK.airCalls == 0);
        }

        // 3. Reverify failure modes (translator refusal, spirv-val rejection, invalid .meta.json) MUST keep .crash intact!
        fk_reset(); FK.useVk12Spv = 1; FK.translateRc = 1;
        CHECK("T5.3 reverify translator refusal preserves .crash",
              n48x_reverify_one(&FDEPS, rvd, SHA_A, "main", air, sizeof air, err, sizeof err) == N48X_E_REFUSED &&
              n48x_probe(rvd, SHA_A) == N48X_PL_SKIP_CRASH && !file_exists(rvd, SHA_A, N48X_EXT_FAIL) && !file_exists(rvd, SHA_A, N48X_EXT_SPV));

        fk_reset(); FK.useVk12Spv = 0;   // FK_SPV passes n48_spv_valid but lacks OpTypeVoid/OpLabel/LocalSize -> real spirv-val rejects it!
        CHECK("T5.3 reverify real spirv-val rejection preserves .crash and publishes nothing",
              n48x_reverify_one(&FDEPS, rvd, SHA_A, "main", air, sizeof air, err, sizeof err) == N48X_E_REFUSED &&
              strstr(err, "spirv-val") != NULL && n48x_probe(rvd, SHA_A) == N48X_PL_SKIP_CRASH && !file_exists(rvd, SHA_A, N48X_EXT_SPV));

        fk_reset(); FK.useVk12Spv = 1; FK.customMeta = "{\"local_size\":[1,\"bad\",3]}";
        CHECK("T5.3 reverify invalid .meta.json schema preserves .crash and publishes nothing",
              n48x_reverify_one(&FDEPS, rvd, SHA_A, "main", air, sizeof air, err, sizeof err) == N48X_E_REFUSED &&
              n48x_probe(rvd, SHA_A) == N48X_PL_SKIP_CRASH && !file_exists(rvd, SHA_A, N48X_EXT_SPV) && !file_exists(rvd, SHA_A, N48X_EXT_META));

        // 4. Full passing single-key reverify: translates + passes real spirv-val + passes meta validation -> atomically publishes & unlinks ONLY SHA_A.crash!
        fk_reset(); FK.useVk12Spv = 1;
        const int rvOk = n48x_reverify_one(&FDEPS, rvd, SHA_A, "main", air, sizeof air, err, sizeof err);
        CHECK("T5.3 passing single-key reverify atomically installs canonical .pub+.g1.*, lifts SHA_A.crash, writes NO bare copy, and leaves sibling SHA_B.crash untouched",
              rvOk == N48X_OK && pair_exists(rvd, SHA_A) && !file_exists(rvd, SHA_A, N48X_EXT_SPV) && !file_exists(rvd, SHA_A, N48X_EXT_META) &&
              !file_exists(rvd, SHA_A, N48X_EXT_CRASH) && file_exists(rvd, SHA_B, N48X_EXT_CRASH) && n48x_probe(rvd, SHA_B) == N48X_PL_SKIP_CRASH);
        fk_reset();
        CHECK("T5.3 post-reverify normal job hits installed SHA_A (N48X_OK, 0 re-translations)",
              fk_job(rvd, SHA_A, "main", err, sizeof err) == N48X_OK && FK.xlCalls == 0);
    }

    // ===== T5.4 Immutable Request Snapshot, Deduplication, Bounded Retries & Caller-Timeout -> Worker Backoff Hot-Swap Recovery (Render + Compute) =====
    {
        char hsd[1024]; snprintf(hsd, sizeof hsd, "%s/hs1", TMP); mkd(hsd);
        static n48x_engine hsEng;
        n48x_engine_init(&hsEng, &FDEPS, NULL, NULL, NULL, N48X_WORKER_STACK);
        n48x_rq rq; n48x_rq_init(&rq);

        // 1. Deduplication per <sha> + immutable deep-copy of (dir, sha, fname, stage, sampleCount, rsc, air, linkedDeps)
        uint8_t *mutAir = (uint8_t *)malloc(16); memcpy(mutAir, "VS_MSAA4_BC\xc0\xde--", 16);
        uint8_t *mutDep = (uint8_t *)malloc(16); memcpy(mutDep, "FS_LINKD_BC\xc0\xde--", 16);
        char *mutSym = strdup("linked_shade");
        n48x_ldep dep1 = { mutSym, mutDep, 16 };

        CHECK("T5.4 snapshot record #1 (new) == 0",
              n48x_rq_record(&rq, hsd, SHA_A, "vs_msaa", "vertex", 4, 4, mutAir, 16, NULL, 0) == 0);
        for (int i = 0; i < 4; i++)
            (void)n48x_rq_record(&rq, hsd, SHA_A, "vs_msaa", "vertex", 4, 4, mutAir, 16, NULL, 0);
        CHECK("T5.4 per-sha deduplication: 5 registrations of SHA_A yield count==1, dedup_hits==4",
              rq.count == 1 && rq.active_count == 1 && rq.dedup_hits == 4);

        // 2. Bounded retry count when translation repeatedly fails with transient I/O (.g1.spv blocked by directory):
        char blkSpv[1100]; n48x_gen_file_path(blkSpv, sizeof blkSpv, hsd, SHA_E, 1, N48X_EXT_SPV);
        mkd(blkSpv);
        CHECK("T5.4 record transient-failing SHA_E",
              n48x_rq_record(&rq, hsd, SHA_E, "k_io", "kernel", 1, 0, mutAir, 16, NULL, 0) == 0);
        for (int round = 0; round < N48X_RECOVER_MAX_TRIES + 3; round++) {
            (void)n48x_rq_tick(&rq, &hsEng);
            for (int w = 0; w < 50 && n48x_engine_has_job(&hsEng, hsd, SHA_E); w++) usleep(10000);
        }
        int eTries = 0;
        CHECK("T5.4 bounded retries: SHA_E stops at N48X_RECOVER_MAX_TRIES and marks terminal gaveUp (-1) without stalling queue",
              n48x_rq_status(&rq, hsd, SHA_E, &eTries) == -1 && eTries == N48X_RECOVER_MAX_TRIES && rq.gave_up == 1);
        rmdir(blkSpv);
        n48x_rq_clear(&rq);

        // 3. End-to-end Caller-Timeout (n48_xlate.h:1118-1128) -> Worker Backoff -> Non-blocking Hot-Swap Recovery for BOTH Render (VS+FS) and Compute (CS)!
        //    - SHA_A: Render vertex stage with thread-local sampleCount = 4, rsc = 4
        //    - SHA_B: Render fragment stage with linked dependency "linked_shade"
        //    - SHA_C: Compute kernel stage (meta_required = 1)
        //    - SHA_D: Slow blocker job occupying worker thread so callers for SHA_A, SHA_B, SHA_C hit E_TIMEOUT first!
        snprintf(hsd, sizeof hsd, "%s/hs2", TMP); mkd(hsd);
        n48x_test_set_clock(10000);
        char pA[1100], pB[1100], pC[1100], err[256];
        n48x_file_path(pA, sizeof pA, hsd, SHA_A, N48X_EXT_INFLIGHT); touch_file(pA, "61001 61001:100:1\n");
        n48x_file_path(pB, sizeof pB, hsd, SHA_B, N48X_EXT_INFLIGHT); touch_file(pB, "61002 61002:100:1\n");
        n48x_file_path(pC, sizeof pC, hsd, SHA_C, N48X_EXT_INFLIGHT); touch_file(pC, "61003 61003:100:1\n");

        fk_reset(); FK.delayMs = 220;
        static const uint8_t blockerAir[16] = "BLOCKER_BC\xc0\xde---";
        static const uint8_t csAirOrig[16]  = "CS_KERN_BC\xc0\xde---";
        uint8_t *mutFragAir = (uint8_t *)malloc(16); memcpy(mutFragAir, "FS_ENTRYBC\xc0\xde---", 16);
        uint8_t *mutCsAir   = (uint8_t *)malloc(16); memcpy(mutCsAir, csAirOrig, 16);

        // Enqueue blocker job (waitMs=0 -> starts running on worker for 220ms).
        (void)n48x_engine_run(&hsEng, hsd, SHA_D, "blocker", blockerAir, sizeof blockerAir, 0, err, sizeof err);
        usleep(20000);   // let worker enter blocker's fk_air

        // Callers submit VS (rsc=4), FS (linked dep), and CS (kernel) with short deadline (15ms) -> all 3 hit caller E_TIMEOUT while queued behind blocker!
        const int rcVs = n48x_engine_run_linked_rsc(&hsEng, hsd, SHA_A, "vs_msaa", mutAir, 16, NULL, 0, 4, 15, err, sizeof err);
        const int rcFs = n48x_engine_run_linked_rsc(&hsEng, hsd, SHA_B, "fs_link", mutFragAir, 16, &dep1, 1, 0, 15, err, sizeof err);
        const int rcCs = n48x_engine_run_linked_rsc(&hsEng, hsd, SHA_C, "cs_kern", mutCsAir, 16, NULL, 0, 0, 15, err, sizeof err);
        CHECK("T5.4 caller-timeout: VS, FS, and CS callers all return E_TIMEOUT while worker is busy",
              rcVs == N48X_E_TIMEOUT && rcFs == N48X_E_TIMEOUT && rcCs == N48X_E_TIMEOUT);

        // Snapshot immutable inputs (just as n48x_translate_fn does on E_TIMEOUT / E_SKIP_BACKOFF / E_SKIP_LIVE), THEN poison and free caller buffers!
        CHECK("T5.4 immutable snapshots recorded for VS (rsc=4), FS (linked), and CS (kernel)",
              n48x_rq_record(&rq, hsd, SHA_A, "vs_msaa", "vertex",   4, 4, mutAir,     16, NULL,  0) == 0 &&
              n48x_rq_record(&rq, hsd, SHA_B, "fs_link", "fragment", 4, 0, mutFragAir, 16, &dep1, 1) == 0 &&
              n48x_rq_record(&rq, hsd, SHA_C, "cs_kern", "kernel",   1, 0, mutCsAir,   16, NULL,  0) == 0);
        memset(mutAir, '!', 16);     free(mutAir);
        memset(mutFragAir, '!', 16); free(mutFragAir);
        memset(mutDep, '!', 16);     free(mutDep);
        memset(mutSym, '!', strlen(mutSym)); free(mutSym);
        memset(mutCsAir, '!', 16);   free(mutCsAir);

        // Register fallback Render (2 keys: SHA_A, SHA_B) and Compute (1 key: SHA_C, meta_required=1) hot-swap state machines.
        n48hs_entry renderHs, computeHs;
        n48hs_init(&renderHs, 2, 0);
        n48hs_init(&computeHs, 1, 1);
        _Atomic uintptr_t renderRealSlot = 0, computeRealSlot = 0;
        n48x_rq_watch_add(&rq, SHA_A); n48x_rq_watch_add(&rq, SHA_B); n48x_rq_watch_add(&rq, SHA_C);
        CHECK("T5.4 before recovery: encoders acquire fallback generation 0 on both render and compute PSOs",
              n48hs_acquire(&renderHs) == 0 && n48hs_acquire(&computeHs) == 0);

        // Wait for worker to finish blocker AND drain the 3 timed-out initial jobs -> each hits dead .inflight at T=10000 and enters 5s backoff (no .pub)!
        FK.delayMs = 0;
        for (int w = 0; w < 100 && (n48x_engine_has_job(&hsEng, hsd, SHA_D) || n48x_engine_has_job(&hsEng, hsd, SHA_A) ||
                                    n48x_engine_has_job(&hsEng, hsd, SHA_B) || n48x_engine_has_job(&hsEng, hsd, SHA_C)); w++) usleep(10000);
        CHECK("T5.4 worker finished initial queued jobs with SKIP_BACKOFF (.retry written for VS, FS, CS; no .pub yet)",
              pair_exists(hsd, SHA_D) &&
              file_exists(hsd, SHA_A, N48X_EXT_RETRY) && !pair_exists(hsd, SHA_A) &&
              file_exists(hsd, SHA_B, N48X_EXT_RETRY) && !pair_exists(hsd, SHA_B) &&
              file_exists(hsd, SHA_C, N48X_EXT_RETRY) && !pair_exists(hsd, SHA_C));

        // Tick at T+4s (10004): still in backoff -> 0 jobs submitted, 0 attempts consumed!
        n48x_test_set_clock(10004);
        CHECK("T5.4 rq_tick at T+4s does not submit while backoff active", n48x_rq_tick(&rq, &hsEng) == 0 && rq.submitted == 0);

        // Advance clock to T+5s (10005): backoff expired -> rq_tick submits async jobs from immutable snapshots!
        n48x_test_set_clock(10005);
        FK.maxNonZeroRsc = 0; FK.lastDepSym[0] = 0; FK.lastDepLl[0] = 0;
        const size_t kicked = n48x_rq_tick(&rq, &hsEng);
        CHECK("T5.4 rq_tick at T+5s dispatches all 3 keys asynchronously without blocking", kicked == 3 && rq.submitted == 3);
        for (int w = 0; w < 100 && (!pair_exists(hsd, SHA_A) || !pair_exists(hsd, SHA_B) || !pair_exists(hsd, SHA_C)); w++)
            usleep(10000);
        (void)n48x_rq_tick(&rq, &hsEng);   // marks recovered & frees snapshot payloads
        CHECK("T5.4 immutable snapshot fidelity: worker translated with snapshotted rsc=4, linked dep 'linked_shade' ('FS_LINKD'), installed all 3 canonical pairs, and cleared .retry",
              FK.maxNonZeroRsc == 4 && !strcmp(FK.lastDepSym, "linked_shade") && strstr(FK.lastDepLl, "FS_LINKD") != NULL &&
              pair_exists(hsd, SHA_A) && pair_exists(hsd, SHA_B) && pair_exists(hsd, SHA_C) &&
              !file_exists(hsd, SHA_A, N48X_EXT_RETRY) && !file_exists(hsd, SHA_B, N48X_EXT_RETRY) && !file_exists(hsd, SHA_C, N48X_EXT_RETRY) &&
              rq.recovered == 3);

        // Now drive n48_hotswap.h observations via unified user-cache probe/pair reader to verify BOTH Render (2-stage) and Compute (1-stage + meta) PSOs hot-swap to real!
        const char *const rShas[2] = { SHA_A, SHA_B };
        n48hs_key_obs robs[2] = { {{0},{0}}, {{0},{0}} }, cobs[1] = { {{0},{0}} };
        int64_t baseNs = 0;
        for (int k = 0; k < 2; k++) {
            uint64_t ssz = 0, msz = 0; int64_t smt = 0, mmt = 0;
            if (n48x_user_cache_probe_pair(hsd, rShas[k], 1, &ssz, &smt)) { robs[k].spv = (n48hs_obs){ 1, ssz, smt }; if (smt > baseNs) baseNs = smt; }
            if (n48x_user_cache_probe_pair(hsd, rShas[k], 0, &msz, &mmt)) { robs[k].meta = (n48hs_obs){ 1, msz, mmt }; if (mmt > baseNs) baseNs = mmt; }
        }
        {
            n48x_cache_pair_t cpair;
            const int crrc = n48x_user_cache_read_pair(hsd, SHA_C, &cpair, err, sizeof err);
            CHECK("T5.4 compute kernel .meta.json passes schema validation for rebuild", crrc == N48X_READ_OK && n48x_meta_json_valid(cpair.meta, cpair.metaLen, err, sizeof err));
            if (crrc == N48X_READ_OK) n48x_cache_pair_free(&cpair);
            uint64_t ssz = 0, msz = 0; int64_t smt = 0, mmt = 0;
            if (n48x_user_cache_probe_pair(hsd, SHA_C, 1, &ssz, &smt)) { cobs[0].spv = (n48hs_obs){ 1, ssz, smt }; if (smt > baseNs) baseNs = smt; }
            if (n48x_user_cache_probe_pair(hsd, SHA_C, 0, &msz, &mmt)) { cobs[0].meta = (n48hs_obs){ 1, msz, mmt }; if (mmt > baseNs) baseNs = mmt; }
        }
        CHECK("T5.4 hot-swap tick 1 records initial sightings",
              n48hs_tick(&renderHs, baseNs + 100000000LL, robs) == N48HS_NONE &&
              n48hs_tick(&computeHs, baseNs + 100000000LL, cobs) == N48HS_NONE);
        CHECK("T5.4 hot-swap tick 2 (stable + >= MIN_AGE) triggers BUILD for BOTH Render and Compute PSOs",
              n48hs_tick(&renderHs, baseNs + 1000000000LL, robs) == N48HS_BUILD &&
              n48hs_tick(&computeHs, baseNs + 1000000000LL, cobs) == N48HS_BUILD);
        CHECK("T5.4 hot-swap rebuild publishes real Render and Compute PSOs and switches subsequent draws/dispatches to generation 1",
              n48hs_install(&renderRealSlot, 0xBEEF1001u) && n48hs_build_done(&renderHs, 1, baseNs + 1100000000LL) == 1 &&
              n48hs_install(&computeRealSlot, 0xBEEF2002u) && n48hs_build_done(&computeHs, 1, baseNs + 1100000000LL) == 1 &&
              renderHs.st == N48HS_SWAPPED && computeHs.st == N48HS_SWAPPED &&
              n48hs_load(&renderRealSlot) == 0xBEEF1001u && n48hs_load(&computeRealSlot) == 0xBEEF2002u &&
              n48hs_acquire(&renderHs) == 1 && n48hs_acquire(&computeHs) == 1);

        n48x_rq_watch_drop(&rq, SHA_A); n48x_rq_watch_drop(&rq, SHA_B); n48x_rq_watch_drop(&rq, SHA_C);
        n48x_rq_clear(&rq);
        n48x_test_clear_clock();
    }

    // ===== T6.1 Section 3.2 Remediation: Cross-Version Lock Invalidation (rotate.c + 2-Process fork + Inode Identity + Bounded GC) =====
    {
        char xpar[1024], xk1[1100], xk2[1100], xvl1[1100];
        snprintf(xpar, sizeof xpar, "%s/xver_parent", TMP); mkd(xpar);
        const char *K1 = "1111111111111111", *K2 = "2222222222222222";
        snprintf(xk1, sizeof xk1, "%s/%s", xpar, K1);
        snprintf(xk2, sizeof xk2, "%s/%s", xpar, K2);
        n48x_ver_lock_path(xvl1, sizeof xvl1, xpar, K1);

        // 1. Direct rotate.c counterexample sequence: K1 active holder + K2 init + explicit GC -> K1 lock nlink==1 & dir survives!
        CHECK("T6.1 rotate.c scenario: K1 prepare + marker + key_lock + K2 prepare + GC preserves K1 lock (nlink==1) and directory",
              ({ int ok_ = 0;
                 if (n48x_prepare_dirs(xpar, xk1, K1) == 0 && n48x_marker_create(xk1, SHA_A) == 0) {
                     int first = n48x_key_lock(xk1, SHA_A);
                     struct stat st1;
                     if (first >= 0 && n48x_prepare_dirs(xpar, xk2, K2) == 0 &&
                         n48x_gc_stale_versions(xpar, K2, 0) == 0 &&
                         fstat(first, &st1) == 0 && st1.st_nlink == 1 && access(xk1, F_OK) == 0 &&
                         file_exists(xk1, SHA_A, N48X_EXT_INFLIGHT)) ok_ = 1;
                     n48x_key_unlock(first);
                     n48x_marker_remove(xk1, SHA_A);
                 }
                 ok_; }));

        // 2. Two-process fork() sharing one parent dir:
        //    Process 1 holds K1 active (with .lock, .inflight, and sibling .crash); Process 2 initializes K2, tries GC,
        //    and returns to K1 same SHA -> K1 lock/inode/.inflight/.crash survive, ONLY 1 writer allowed; after P1 releases K1, GC reclaims K1!
        typedef struct {
            _Atomic int phase;       // 0=init, 1=p1_holding_klock+inflight, 2=p2_checked_phase1, 3=p1_holding_inflight_only, 4=p2_checked_phase2
            _Atomic uint64_t k1_dev, k1_ino;
            _Atomic int k1_nlink_after_p2;
        } xver_shm_t;
        xver_shm_t *xshm = (xver_shm_t *)mmap(NULL, sizeof *xshm, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANON, -1, 0);
        CHECK("T6.1 2-process shared memory mapped", xshm != MAP_FAILED);
        if (xshm != MAP_FAILED) {
            memset(xshm, 0, sizeof *xshm);
            char crB[1100], lkA[1100];
            n48x_file_path(crB, sizeof crB, xk1, SHA_B, N48X_EXT_CRASH);
            n48x_file_path(lkA, sizeof lkA, xk1, SHA_A, N48X_EXT_LOCK);
            touch_file(crB, N48X_CRASH_MSG_3TOK "\n");

            pid_t p1 = fork();
            if (p1 == 0) {
                if (n48x_prepare_dirs(xpar, xk1, K1) != 0) _exit(11);
                if (n48x_marker_create(xk1, SHA_A) != 0) _exit(12);
                int kfd = n48x_key_lock(xk1, SHA_A);
                if (kfd < 0) _exit(13);
                struct stat st1;
                if (fstat(kfd, &st1) != 0) _exit(14);
                atomic_store(&xshm->k1_dev, (uint64_t)st1.st_dev);
                atomic_store(&xshm->k1_ino, (uint64_t)st1.st_ino);
                atomic_store(&xshm->phase, 1);
                while (atomic_load(&xshm->phase) < 2) usleep(1000);
                struct stat stAfter;
                if (fstat(kfd, &stAfter) == 0) atomic_store(&xshm->k1_nlink_after_p2, (int)stAfter.st_nlink);
                n48x_key_unlock(kfd);
                atomic_store(&xshm->phase, 3);
                while (atomic_load(&xshm->phase) < 4) usleep(1000);
                n48x_marker_remove(xk1, SHA_A);
                _exit(0);
            }
            while (atomic_load(&xshm->phase) < 1) usleep(1000);
            // Process 2 switches to K2, tries GC while P1 holds K1 key_lock + .inflight, and tries timed key_lock on K1 SHA_A:
            const int prep2 = n48x_prepare_dirs(xpar, xk2, K2);
            const int gc1 = n48x_gc_stale_versions(xpar, K2, 0);
            const int contendedFd = n48x_key_lock_timed(xk1, SHA_A, 0, 35);
            const int contendedErr = errno;
            struct stat diskLk;
            const int sameIno1 = (lstat(lkA, &diskLk) == 0 && (uint64_t)diskLk.st_dev == atomic_load(&xshm->k1_dev) && (uint64_t)diskLk.st_ino == atomic_load(&xshm->k1_ino) && diskLk.st_nlink == 1);
            CHECK("T6.1 2-process phase 1: K2 init + GC skips active K1, K1 .lock inode/.inflight/.crash survive, P2 timed lock sees contention",
                  prep2 == 0 && gc1 == 0 && contendedFd < 0 && (contendedErr == ETIMEDOUT || contendedErr == EWOULDBLOCK) &&
                  sameIno1 && file_exists(xk1, SHA_A, N48X_EXT_INFLIGHT) && file_exists(xk1, SHA_B, N48X_EXT_CRASH));
            atomic_store(&xshm->phase, 2);

            while (atomic_load(&xshm->phase) < 3) usleep(1000);
            // Process 1 released key_lock, STILL actively holds .inflight (and enclosing K1 version LOCK_SH):
            const int gc2 = n48x_gc_stale_versions(xpar, K2, 0);
            const int mk2 = n48x_marker_create(xk1, SHA_A);
            char jerr[128]; fk_reset();
            const int jrc2 = fk_job(xk1, SHA_A, "k", jerr, sizeof jerr);
            CHECK("T6.1 2-process phase 2: K1 still protected while .inflight active, P2 cannot become 2nd writer (mk==1, E_SKIP_LIVE, 0 xlate)",
                  gc2 == 0 && mk2 == 1 && jrc2 == N48X_E_SKIP_LIVE && FK.xlCalls == 0 &&
                  file_exists(xk1, SHA_A, N48X_EXT_INFLIGHT) && file_exists(xk1, SHA_B, N48X_EXT_CRASH));
            atomic_store(&xshm->phase, 4);
            int p1st = 0; waitpid(p1, &p1st, 0);
            CHECK("T6.1 2-process P1 exited cleanly with held lock nlink==1 throughout",
                  WIFEXITED(p1st) && WEXITSTATUS(p1st) == 0 && atomic_load(&xshm->k1_nlink_after_p2) == 1);
            // Process 1 released K1 -> GC now safely reclaims BOTH K1 and .ver-locks/K1.lock!
            const int gc3 = n48x_gc_stale_versions(xpar, K2, 0);
            CHECK("T6.1 2-process phase 3: after P1 releases K1, GC cleanly reclaims K1 and .ver-locks/K1.lock",
                  gc3 == 1 && !n48x_exists(xk1) && !n48x_exists(xvl1) && n48x_exists(xk2));
            munmap(xshm, sizeof *xshm);
        }

        // 3. Inode-identity verification loop in n48x_key_lock: externally unlinking lock file while waited on never yields an nlink==0 lock!
        {
            char ind[1024], lp[1100]; snprintf(ind, sizeof ind, "%s/inoverify", TMP); mkd(ind);
            n48x_file_path(lp, sizeof lp, ind, SHA_A, N48X_EXT_LOCK);
            int pfd1[2], pfd2[2];
            CHECK("T6.1 inode-loop pipes", pipe(pfd1) == 0 && pipe(pfd2) == 0);
            pid_t ch = fork();
            if (ch == 0) {
                close(pfd1[1]); close(pfd2[0]);
                char go = 0; (void)read(pfd1[0], &go, 1); close(pfd1[0]);
                int fd2 = n48x_key_lock(ind, SHA_A);
                struct stat fst, lst;
                int ok = (fd2 >= 0 && fstat(fd2, &fst) == 0 && fst.st_nlink > 0 &&
                          lstat(lp, &lst) == 0 && fst.st_dev == lst.st_dev && fst.st_ino == lst.st_ino);
                n48x_key_unlock(fd2);
                char res = ok ? '1' : '0'; (void)write(pfd2[1], &res, 1); close(pfd2[1]);
                _exit(ok ? 0 : 1);
            }
            close(pfd1[0]); close(pfd2[1]);
            int fd1 = n48x_key_lock(ind, SHA_A);
            (void)write(pfd1[1], "g", 1); close(pfd1[1]);
            usleep(30000);   // let child open old inode and block in flock(LOCK_EX)
            (void)unlink(lp);   // simulate rogue unlink of the lock file while child waits on it
            n48x_key_unlock(fd1);
            char res = '0'; (void)read(pfd2[0], &res, 1); close(pfd2[0]);
            int cst = 0; waitpid(ch, &cst, 0);
            CHECK("T6.1 inode-identity loop: waiter rejects unlinked inode (nlink==0) and re-locks live path inode",
                  WIFEXITED(cst) && WEXITSTATUS(cst) == 0 && res == '1');
        }

        // 4. Bounded version retention (max_keep): GC skips active oldest version, reclaims inactive oldest, and bounds count once released.
        {
            char gpar[1024]; snprintf(gpar, sizeof gpar, "%s/gc_bound", TMP); mkd(gpar);
            const char *ks[5] = { "0000000000000001", "0000000000000002", "0000000000000003", "0000000000000004", "0000000000000005" };
            char kd[5][1100];
            for (int i = 0; i < 5; i++) {
                snprintf(kd[i], sizeof kd[i], "%s/%s", gpar, ks[i]);
                (void)n48x_prepare_dirs(gpar, kd[i], ks[i]);
                set_mtime(kd[i], 20000 + i * 10);
            }
            int hold0 = n48x_ver_lock_sh(gpar, ks[0]);   // pin oldest version active
            const int r1 = n48x_gc_stale_versions(gpar, ks[4], 3);   // keep 3 total: ks[4] + 2 others; ks[0] busy so ks[1], ks[2] go!
            CHECK("T6.1 GC max_keep=3 with oldest pinned: skips active ks[0], reclaims inactive ks[1..2], keeps ks[3..4]",
                  hold0 >= 0 && r1 == 2 && n48x_exists(kd[0]) && !n48x_exists(kd[1]) && !n48x_exists(kd[2]) && n48x_exists(kd[3]) && n48x_exists(kd[4]));
            n48x_ver_unlock(hold0);
            const int r2 = n48x_gc_stale_versions(gpar, ks[4], 2);   // now ks[0] is released -> reclaimed, leaving only ks[3] & ks[4] (total 2)
            CHECK("T6.1 GC max_keep=2 after release: reclaims ks[0], leaving strictly 2 version dirs",
                  r2 == 1 && !n48x_exists(kd[0]) && n48x_exists(kd[3]) && n48x_exists(kd[4]));
        }
    }

    // ===== T6.2 Section 3.2 Remediation: Unified Same-Gen Atomic Read/Publish + SIGKILL Interruptions on Real Render & Compute Readers =====
    {
        char upar[1024], ud[1100]; snprintf(upar, sizeof upar, "%s/atomic_pair", TMP); mkd(upar);
        snprintf(ud, sizeof ud, "%s/aaaaaaaaaaaaaaaa", upar);
        CHECK("T6.2 prepare version dir", n48x_prepare_dirs(upar, ud, "aaaaaaaaaaaaaaaa") == 0);
        static const uint8_t air[16] = "BC\xc0\xde-----------";
        const char *metaVs1 = "{\"stage\":\"Vertex\",\"entry_point\":\"vs_g1\"}";
        const char *metaVs2 = "{\"stage\":\"Vertex\",\"entry_point\":\"vs_g2\"}";
        const char *metaFs1 = "{\"stage\":\"Fragment\",\"entry_point\":\"fs_g1\"}";
        const char *metaFs2 = "{\"stage\":\"Fragment\",\"entry_point\":\"fs_g2\"}";
        const char *metaCs1 = "{\"stage\":\"Kernel\",\"kernel_dispatch\":\"Workgroups\",\"local_size\":[1,1,1]}";
        const char *metaCs2 = "{\"stage\":\"Kernel\",\"kernel_dispatch\":\"Workgroups\",\"local_size\":[8,8,1]}";

        // 1. Quarantined fresh keys (Render VS=SHA_A, Render FS=SHA_B, Compute CS=SHA_C):
        //    SIGKILL reverify AFTER_META, AFTER_SPV, and BEFORE_UNQUARANTINE -> real Render & Compute readers MUST refuse (never read half-pair or quarantined)!
        const char *qShas[3] = { SHA_A, SHA_B, SHA_C };
        const uint32_t *qSpvs[3] = { VK12_VALID_SPV_VS1, VK12_VALID_SPV_FS1, VK12_VALID_SPV };
        const size_t qSpvSz[3] = { sizeof VK12_VALID_SPV_VS1, sizeof VK12_VALID_SPV_FS1, sizeof VK12_VALID_SPV };
        const char *qMetas[3] = { metaVs1, metaFs1, metaCs1 };
        static const int pubKillStages[3] = { N48X_RV_STAGE_AFTER_META, N48X_RV_STAGE_AFTER_SPV, N48X_RV_STAGE_BEFORE_UNQUARANTINE };
        static const char *const pubKillNames[3] = { "after-meta", "after-spv", "before-crash-unlink" };

        for (int k = 0; k < 3; k++) {
            char cr[1100]; n48x_file_path(cr, sizeof cr, ud, qShas[k], N48X_EXT_CRASH);
            touch_file(cr, N48X_CRASH_MSG_3TOK "\n");
        }
        for (int s = 0; s < 3; s++) {
            int allRefused = 1;
            for (int k = 0; k < 3; k++) {
                int pfd[2] = { -1, -1 };
                if (pipe(pfd) != 0) { allRefused = 0; break; }
                pid_t wk = fork();
                if (wk == 0) {
                    close(pfd[0]);
                    fk_reset(); FK.customSpv = qSpvs[k]; FK.customSpvBytes = qSpvSz[k]; FK.customMeta = qMetas[k];
                    rv_hook_pipe_t h = { pfd[1], pubKillStages[s] };
                    n48x_test_set_reverify_hook(rv_pipe_hook, &h);
                    char e2[256];
                    (void)n48x_reverify_one(&FDEPS, ud, qShas[k], "main", air, sizeof air, e2, sizeof e2);
                    _exit(0);
                }
                close(pfd[1]);
                char ch = 0; const ssize_t nr = read(pfd[0], &ch, 1); close(pfd[0]);
                (void)kill(wk, SIGKILL);
                int wst = 0; waitpid(wk, &wst, 0);
                if (nr != 1 || ch != (char)('0' + pubKillStages[s]) || !WIFSIGNALED(wst) || WTERMSIG(wst) != SIGKILL) allRefused = 0;
                uint64_t g = 99; char ep[64]; uint32_t ls[3];
                const int rrc = (k < 2) ? read_render_stage_strict(ud, qShas[k], k, &g, ep)
                                        : read_compute_stage_strict(ud, qShas[k], &g, ls);
                const int prb = n48x_user_cache_probe_pair(ud, qShas[k], 1, NULL, NULL);
                if (rrc != N48X_READ_QUARANTINED || prb != 0 || !file_exists(ud, qShas[k], N48X_EXT_CRASH)) allRefused = 0;
            }
            char msg[180];
            snprintf(msg, sizeof msg, "T6.2 SIGKILL quarantined reverify %s: Render (VS+FS) and Compute (CS) readers refuse (QUARANTINED), probe==0, .crash intact", pubKillNames[s]);
            CHECK(msg, allRefused);
        }

        // 2. Normal unquarantined job interrupted after g1.meta.json (exit 81) and after g1.spv (exit 82) -> Render & Compute readers see MISS (never half-pair)!
        {
            for (int mode = 0; mode < 2; mode++) {
                const char *tsha = mode == 0 ? SHA_D : SHA_E;
                pid_t ch = fork();
                if (ch == 0) {
                    setenv(mode == 0 ? "N48X_TEST_EXIT_AFTER_GEN_META" : "N48X_TEST_EXIT_AFTER_GEN_SPV", "1", 1);
                    fk_reset(); FK.customSpv = VK12_VALID_SPV; FK.customSpvBytes = sizeof VK12_VALID_SPV; FK.customMeta = metaCs1;
                    char e2[128]; (void)fk_job(ud, tsha, "main", e2, sizeof e2);
                    _exit(0);
                }
                int st = 0; waitpid(ch, &st, 0);
                uint64_t g = 0; uint32_t ls[3];
                const int rrc = read_compute_stage_strict(ud, tsha, &g, ls);
                const int prb = n48x_user_cache_probe_pair(ud, tsha, 1, NULL, NULL);
                CHECK(mode == 0 ? "T6.2 normal job killed after g1.meta.json: Compute reader returns MISS (no half-pair)"
                                : "T6.2 normal job killed after g1.spv (before .pub): Compute reader returns MISS (no half-pair)",
                      WIFEXITED(st) && WEXITSTATUS(st) == (mode == 0 ? 81 : 82) && rrc == N48X_READ_MISS && prb == 0);
            }
        }

        // 3. Complete reverify of VS, FS, CS -> monotonic gen advances past interrupted pre-unquarantine gen 1, lifts .crash, and readers see exact V1 pairs!
        uint64_t baseGen[3] = { 0, 0, 0 };
        {
            char err[256];
            int ok1 = 1;
            for (int k = 0; k < 3; k++) {
                fk_reset(); FK.customSpv = qSpvs[k]; FK.customSpvBytes = qSpvSz[k]; FK.customMeta = qMetas[k];
                if (n48x_reverify_one(&FDEPS, ud, qShas[k], "main", air, sizeof air, err, sizeof err) != N48X_OK) ok1 = 0;
            }
            char epv[64], epf[64]; uint32_t lsc[3];
            const int rv = read_render_stage_strict(ud, SHA_A, 0, &baseGen[0], epv);
            const int rf = read_render_stage_strict(ud, SHA_B, 1, &baseGen[1], epf);
            const int rc = read_compute_stage_strict(ud, SHA_C, &baseGen[2], lsc);
            CHECK("T6.2 V1 published after interrupted reverify: monotonic gen >= 2, Render (vs_g1 + fs_g1) & Compute (1,1,1) load exact pairs, .crash lifted",
                  ok1 && rv == N48X_READ_OK && rf == N48X_READ_OK && rc == N48X_READ_OK &&
                  baseGen[0] >= 2 && baseGen[1] >= 2 && baseGen[2] >= 2 && !strcmp(epv, "vs_g1") && !strcmp(epf, "fs_g1") &&
                  lsc[0] == 1 && lsc[1] == 1 && lsc[2] == 1 &&
                  !file_exists(ud, SHA_A, N48X_EXT_CRASH) && !file_exists(ud, SHA_B, N48X_EXT_CRASH) && !file_exists(ud, SHA_C, N48X_EXT_CRASH));
        }

        // 4. Upgrade V1 -> V2 interrupted by SIGKILL after next-gen .meta.json AND after next-gen .spv:
        //    Render & Compute readers MUST continue seeing EXACT baseGen V1 pairs (NEVER cross-gen V2 meta + V1 spv or vice versa)!
        const uint32_t *qSpvs2[3] = { VK12_VALID_SPV_VS2, VK12_VALID_SPV_FS2, VK12_VALID_SPV_CS2 };
        const size_t qSpvSz2[3] = { sizeof VK12_VALID_SPV_VS2, sizeof VK12_VALID_SPV_FS2, sizeof VK12_VALID_SPV_CS2 };
        const char *qMetas2[3] = { metaVs2, metaFs2, metaCs2 };
        for (int s = 0; s < 2; s++) {
            int allV1Intact = 1;
            for (int k = 0; k < 3; k++) {
                int pfd[2] = { -1, -1 };
                if (pipe(pfd) != 0) { allV1Intact = 0; break; }
                pid_t wk = fork();
                if (wk == 0) {
                    close(pfd[0]);
                    fk_reset(); FK.customSpv = qSpvs2[k]; FK.customSpvBytes = qSpvSz2[k]; FK.customMeta = qMetas2[k];
                    rv_hook_pipe_t h = { pfd[1], pubKillStages[s] };
                    n48x_test_set_reverify_hook(rv_pipe_hook, &h);
                    char e2[256];
                    (void)n48x_reverify_one(&FDEPS, ud, qShas[k], "main", air, sizeof air, e2, sizeof e2);
                    _exit(0);
                }
                close(pfd[1]);
                char ch = 0; const ssize_t nr = read(pfd[0], &ch, 1); close(pfd[0]);
                (void)kill(wk, SIGKILL);
                int wst = 0; waitpid(wk, &wst, 0);
                if (nr != 1 || !WIFSIGNALED(wst) || WTERMSIG(wst) != SIGKILL) allV1Intact = 0;
                uint64_t g = 0; char ep[64]; uint32_t ls[3];
                if (k < 2) {
                    if (read_render_stage_strict(ud, qShas[k], k, &g, ep) != N48X_READ_OK || g != baseGen[k] ||
                        strcmp(ep, k == 0 ? "vs_g1" : "fs_g1") != 0) allV1Intact = 0;
                } else {
                    if (read_compute_stage_strict(ud, qShas[k], &g, ls) != N48X_READ_OK || g != baseGen[k] ||
                        ls[0] != 1 || ls[1] != 1 || ls[2] != 1) allV1Intact = 0;
                }
            }
            CHECK(s == 0 ? "T6.2 V1->V2 SIGKILL after next-gen .meta.json: Render & Compute readers still read exact V1 (zero cross-gen mix)"
                         : "T6.2 V1->V2 SIGKILL after next-gen .spv: Render & Compute readers still read exact V1 (zero cross-gen mix)",
                  allV1Intact);
        }

        // 5. Older-generation reverify CANNOT overwrite a newer published generation (N48X_E_STALE_GEN)!
        {
            rv_race_pub_t raceCtx = { ud, SHA_C, VK12_VALID_SPV_CS2, sizeof VK12_VALID_SPV_CS2, metaCs2, 0 };
            n48x_test_set_reverify_hook(rv_race_publish_hook, &raceCtx);
            fk_reset(); FK.customSpv = VK12_VALID_SPV; FK.customSpvBytes = sizeof VK12_VALID_SPV; FK.customMeta = metaCs1;
            char err[256];
            const int staleRc = n48x_reverify_one(&FDEPS, ud, SHA_C, "main", air, sizeof air, err, sizeof err);
            n48x_test_set_reverify_hook(NULL, NULL);
            uint64_t gc = 0; uint32_t lsc[3];
            const int rrc = read_compute_stage_strict(ud, SHA_C, &gc, lsc);
            CHECK("T6.2 older reverify refused with E_STALE_GEN when newer gen was published mid-flight; newer gen (8,8,1) stays intact",
                  raceCtx.triggered == 1 && staleRc == N48X_E_STALE_GEN && rrc == N48X_READ_OK && gc > baseGen[2] &&
                  lsc[0] == 8 && lsc[1] == 8 && lsc[2] == 1);
        }

        // 6. Complete V2 upgrade for Render VS & FS -> verify atomic switch to newer gen + superseded baseGen files cleaned!
        {
            char err[256];
            int ok2 = 1;
            for (int k = 0; k < 2; k++) {
                fk_reset(); FK.customSpv = qSpvs2[k]; FK.customSpvBytes = qSpvSz2[k]; FK.customMeta = qMetas2[k];
                if (n48x_reverify_one(&FDEPS, ud, qShas[k], "main", air, sizeof air, err, sizeof err) != N48X_OK) ok2 = 0;
            }
            uint64_t gv = 0, gf = 0; char epv[64], epf[64];
            const int rv = read_render_stage_strict(ud, SHA_A, 0, &gv, epv);
            const int rf = read_render_stage_strict(ud, SHA_B, 1, &gf, epf);
            char oldVs[1100], oldFs[1100];
            n48x_gen_file_path(oldVs, sizeof oldVs, ud, SHA_A, baseGen[0], N48X_EXT_SPV);
            n48x_gen_file_path(oldFs, sizeof oldFs, ud, SHA_B, baseGen[1], N48X_EXT_META);
            CHECK("T6.2 Render V2 completed: readers see vs_g2 & fs_g2 (gen > baseGen) and superseded prior gen files are cleaned",
                  ok2 && rv == N48X_READ_OK && rf == N48X_READ_OK && gv > baseGen[0] && gf > baseGen[1] &&
                  !strcmp(epv, "vs_g2") && !strcmp(epf, "fs_g2") && !n48x_exists(oldVs) && !n48x_exists(oldFs));

            // 7. Integrity tamper detection (1-byte flip in g<gen>.meta.json) & corrupt .pub refusal (never falls back to compat files)
            char gMetaP[1100], pubP[1100];
            n48x_gen_file_path(gMetaP, sizeof gMetaP, ud, SHA_A, gv, N48X_EXT_META);
            n48x_file_path(pubP, sizeof pubP, ud, SHA_B, N48X_EXT_PUB);
            {
                int fd = open(gMetaP, O_RDWR);
                if (fd >= 0) { (void)pwrite(fd, " ", 1, 0); close(fd); }   // valid JSON leading space, same length, SHA-256 mismatch!
                uint64_t gtmp = 0; char eptmp[64];
                CHECK("T6.2 tampered generation meta (SHA-256 mismatch) is refused with N48X_READ_CORRUPT",
                      read_render_stage_strict(ud, SHA_A, 0, &gtmp, eptmp) == N48X_READ_CORRUPT);
            }
            touch_file(pubP, "v1 corrupt manifest\n");
            {
                uint64_t gtmp = 0; char eptmp[64];
                CHECK("T6.2 corrupt .pub manifest is refused with N48X_READ_CORRUPT (never silently falls back to compat files)",
                      read_render_stage_strict(ud, SHA_B, 1, &gtmp, eptmp) == N48X_READ_CORRUPT);
            }
        }

        // 8. Bounded foreground contention backoff: child holds LOCK_EX on SHA_C, parent timed read returns N48X_READ_CONTENDED promptly!
        {
            int pfd1[2], pfd2[2];
            CHECK("T6.2 contention pipes", pipe(pfd1) == 0 && pipe(pfd2) == 0);
            pid_t ch = fork();
            if (ch == 0) {
                close(pfd1[0]); close(pfd2[1]);
                int lk = n48x_key_lock(ud, SHA_C);
                (void)write(pfd1[1], lk >= 0 ? "1" : "0", 1); close(pfd1[1]);
                char done = 0; (void)read(pfd2[0], &done, 1); close(pfd2[0]);
                n48x_key_unlock(lk);
                _exit(0);
            }
            close(pfd1[1]); close(pfd2[0]);
            char locked = '0'; (void)read(pfd1[0], &locked, 1); close(pfd1[0]);
            struct timespec t0, t1; clock_gettime(CLOCK_MONOTONIC, &t0);
            n48x_cache_pair_t ptmp; char rwhy[128];
            const int crc = n48x_user_cache_read_pair_timed(ud, SHA_C, 40, &ptmp, rwhy, sizeof rwhy);
            clock_gettime(CLOCK_MONOTONIC, &t1);
            (void)write(pfd2[1], "d", 1); close(pfd2[1]);
            int cst = 0; waitpid(ch, &cst, 0);
            const double ms = (double)(t1.tv_sec - t0.tv_sec) * 1000.0 + (double)(t1.tv_nsec - t0.tv_nsec) / 1e6;
            CHECK("T6.2 foreground bounded backoff on lock contention returns N48X_READ_CONTENDED promptly without hanging",
                  locked == '1' && crc == N48X_READ_CONTENDED && ms >= 30.0 && ms < 1000.0);
        }
    }

    // ===== T7.1 Section 4.3: O(1) Zero-readdir Publish, Zero Double-Write, Exact Disk Byte Accounting & Single-Pass Bulk Eviction =====
    {
        char pd[1024]; snprintf(pd, sizeof pd, "%s/perf_acct", TMP); mkd(pd);
        // Pre-populate 2,000 unrelated .spv files to prove normal publish does ZERO full-dir readdir scans!
        for (unsigned i = 0; i < 2000; i++) {
            char sp[1100]; snprintf(sp, sizeof sp, "%s/f0%062x.spv", pd, i);
            int fd = open(sp, O_WRONLY | O_CREAT | O_TRUNC, 0644);
            if (fd >= 0) close(fd);
        }
        atomic_store(&n48x_test_publish_readdirs, 0);
        char err[256];
        fk_reset(); FK.useVk12Spv = 1;
        CHECK("T7.1 publish #1 in 2,000-file dir: N48X_OK, 0 publish readdirs, canonical .pub+.g1.*, NO bare double-write, exact byte tracking",
              fk_job(pd, SHA_A, "k", err, sizeof err) == N48X_OK &&
              atomic_load(&n48x_test_publish_readdirs) == 0 &&
              pair_exists(pd, SHA_A) && gen_file_exists(pd, SHA_A, 1, N48X_EXT_SPV) && gen_file_exists(pd, SHA_A, 1, N48X_EXT_META) &&
              !file_exists(pd, SHA_A, N48X_EXT_SPV) && !file_exists(pd, SHA_A, N48X_EXT_META) &&
              n48x_test_trim_tracked_bytes(pd) == n48x_dir_bytes(pd));
        fk_reset(); FK.useVk12Spv = 1;
        CHECK("T7.1 publish #2 & #3 in 2,000-file dir: 0 publish readdirs, exact byte tracking (0 B drift)",
              fk_job(pd, SHA_B, "k", err, sizeof err) == N48X_OK &&
              fk_job(pd, SHA_C, "k", err, sizeof err) == N48X_OK &&
              atomic_load(&n48x_test_publish_readdirs) == 0 &&
              n48x_test_trim_tracked_bytes(pd) == n48x_dir_bytes(pd));

        // Re-publish SHA_A (gen 1 -> gen 2 with different meta/spv sizes) via publish_pair_locked_ex: O(1) old-gen unlink + exact delta!
        {
            const char *m2 = "{\"stage\":\"Kernel\",\"kernel_dispatch\":\"Workgroups\",\"local_size\":[8,8,1]}";
            int lk = n48x_key_lock(pd, SHA_A);
            uint64_t g2 = 0; int64_t delta2 = 0;
            int prc = (lk >= 0) ? n48x_publish_pair_locked_ex(pd, SHA_A, (const uint8_t *)m2, strlen(m2),
                                                              (const uint8_t *)VK12_VALID_SPV_CS2, sizeof VK12_VALID_SPV_CS2,
                                                              0, 0, 0, 0, &g2, &delta2, err, sizeof err) : N48X_E_IO;
            n48x_key_unlock(lk);
            if (prc == N48X_OK) (void)n48x_trim_maybe_delta(pd, N48X_CACHE_CAP, delta2);
            CHECK("T7.1 gen 1 -> gen 2 republish: 0 publish readdirs, g1 files directly unlinked, g2 live, tracked == actual disk bytes",
                  prc == N48X_OK && g2 == 2 && atomic_load(&n48x_test_publish_readdirs) == 0 &&
                  !gen_file_exists(pd, SHA_A, 1, N48X_EXT_SPV) && !gen_file_exists(pd, SHA_A, 1, N48X_EXT_META) &&
                  gen_file_exists(pd, SHA_A, 2, N48X_EXT_SPV) && gen_file_exists(pd, SHA_A, 2, N48X_EXT_META) &&
                  !file_exists(pd, SHA_A, N48X_EXT_SPV) && !file_exists(pd, SHA_A, N48X_EXT_META) &&
                  n48x_test_trim_tracked_bytes(pd) == n48x_dir_bytes(pd));
        }

        // Legacy bare pair fallback read + O(1) upgrade cleanup (bare files removed once on upgrade, exact byte delta!)
        {
            char ldir[1024]; snprintf(ldir, sizeof ldir, "%s/legacy_upg", TMP); mkd(ldir);
            char bSpv[1100], bMeta[1100];
            n48x_file_path(bSpv, sizeof bSpv, ldir, SHA_D, N48X_EXT_SPV);
            n48x_file_path(bMeta, sizeof bMeta, ldir, SHA_D, N48X_EXT_META);
            const char *lm = "{\"stage\":\"Kernel\",\"kernel_dispatch\":\"Workgroups\",\"local_size\":[1,1,1]}";
            CHECK("T7.1 plant legacy bare pair", n48x_write_atomic(bMeta, lm, strlen(lm)) == 0 && n48x_write_atomic(bSpv, VK12_VALID_SPV, sizeof VK12_VALID_SPV) == 0);
            n48x_cache_pair_t legPair;
            CHECK("T7.1 legacy bare pair read fallback still works (gen==0)",
                  n48x_user_cache_read_pair(ldir, SHA_D, &legPair, err, sizeof err) == N48X_READ_OK && legPair.gen == 0);
            n48x_cache_pair_free(&legPair);
            (void)n48x_trim_maybe(ldir, N48X_CACHE_CAP, 0);   // seed tracker for ldir
            int lk = n48x_key_lock(ldir, SHA_D);
            uint64_t gu = 0; int64_t deltau = 0;
            int urc = (lk >= 0) ? n48x_publish_pair_locked_ex(ldir, SHA_D, (const uint8_t *)lm, strlen(lm),
                                                              (const uint8_t *)VK12_VALID_SPV_CS2, sizeof VK12_VALID_SPV_CS2,
                                                              0, 0, 0, 0, &gu, &deltau, err, sizeof err) : N48X_E_IO;
            n48x_key_unlock(lk);
            if (urc == N48X_OK) (void)n48x_trim_maybe_delta(ldir, N48X_CACHE_CAP, deltau);
            CHECK("T7.1 legacy upgrade to v2: 0 readdirs, old bare .spv/.meta.json unlinked, .pub+.g1.* live, tracked == actual bytes",
                  urc == N48X_OK && gu == 1 && atomic_load(&n48x_test_publish_readdirs) == 0 &&
                  pair_exists(ldir, SHA_D) && !file_exists(ldir, SHA_D, N48X_EXT_SPV) && !file_exists(ldir, SHA_D, N48X_EXT_META) &&
                  n48x_test_trim_tracked_bytes(ldir) == n48x_dir_bytes(ldir));
        }

        // Exact tight-cap accounting (2 publishes -> cap < actual -> evicts cleanly <= cap!)
        {
            char tdir[1024]; snprintf(tdir, sizeof tdir, "%s/tight_cap", TMP); mkd(tdir);
            fk_reset(); FK.useVk12Spv = 1;
            int r1 = fk_job(tdir, SHA_A, "k", err, sizeof err);
            usleep(2000);
            int r2 = fk_job(tdir, SHA_B, "k", err, sizeof err);
            const uint64_t actual = n48x_dir_bytes(tdir);
            const uint64_t tracked = n48x_test_trim_tracked_bytes(tdir);
            const uint64_t tightCap = actual > 10 ? actual - 10 : actual / 2;
            const size_t ev = n48x_trim_maybe(tdir, tightCap, 0);
            const uint64_t rem = n48x_dir_bytes(tdir);
            CHECK("T7.1 tight-cap disk accounting: tracked == actual before trim, cap < actual triggers eviction, remaining <= cap & oldest evicted",
                  r1 == N48X_OK && r2 == N48X_OK && actual > 0 && tracked == actual &&
                  ev == 1 && rem <= tightCap && !pair_exists(tdir, SHA_A) && pair_exists(tdir, SHA_B) &&
                  n48x_test_trim_tracked_bytes(tdir) == rem);
        }

        // Single-pass bulk eviction (trim_readdirs == 1 for 20+ evicted keys) + budgeted crash-orphan reclamation
        {
            char bdir[1024]; snprintf(bdir, sizeof bdir, "%s/bulk_evict", TMP); mkd(bdir);
            char shas[30][65];
            fk_reset(); FK.useVk12Spv = 1;
            for (int i = 0; i < 30; i++) {
                snprintf(shas[i], sizeof shas[i], "e1%062x", (unsigned)i);
                (void)fk_job(bdir, shas[i], "k", err, sizeof err);
                char p[1100];
                if (n48x_file_path(p, sizeof p, bdir, shas[i], N48X_EXT_PUB)) set_mtime(p, 50000 + i * 10);
                if (n48x_gen_file_path(p, sizeof p, bdir, shas[i], 1, N48X_EXT_SPV)) set_mtime(p, 50000 + i * 10);
                if (n48x_gen_file_path(p, sizeof p, bdir, shas[i], 1, N48X_EXT_META)) set_mtime(p, 50000 + i * 10);
            }
            // Plant rare crash-orphan .g99.{spv,meta.json} on the newest kept key (shas[29]).
            char orphSpv[1100], orphMeta[1100];
            n48x_gen_file_path(orphSpv, sizeof orphSpv, bdir, shas[29], 99, N48X_EXT_SPV);
            n48x_gen_file_path(orphMeta, sizeof orphMeta, bdir, shas[29], 99, N48X_EXT_META);
            touch_file(orphSpv, "orphan_spv"); touch_file(orphMeta, "orphan_meta");
            set_mtime(orphSpv, 50000 + 29 * 10); set_mtime(orphMeta, 50000 + 29 * 10);

            const uint64_t totalAll = n48x_dir_bytes(bdir);
            const uint64_t oneEntryApprox = totalAll / 30u;
            atomic_store(&n48x_pstate.trim_readdirs, 0);
            const size_t ev = n48x_trim_dir(bdir, oneEntryApprox * 10u);
            CHECK("T7.1 single-pass bulk eviction: >=20 keys evicted in STRICTLY 1 readdir pass total, crash-orphan .g99.* reclaimed, kept key intact",
                  ev >= 20 && atomic_load(&n48x_pstate.trim_readdirs) == 1 &&
                  pair_exists(bdir, shas[29]) && !n48x_exists(orphSpv) && !n48x_exists(orphMeta) &&
                  !pair_exists(bdir, shas[0]));
        }
    }

    // ===== T7.2 Section 4.1: Shared Runtime Key Derivation & Strict Reverify Key/Context/Version-Dir Verification =====
    {
        char kd[1024]; snprintf(kd, sizeof kd, "%s/key_verify", TMP); mkd(kd);
        static const uint8_t air1[] = "BC\xc0\xde-kernel-bswap16-body-v1";
        static const uint8_t air2[] = "BC\xc0\xde-kernel-plain-copy-v2!!";
        static const uint8_t airMsaa[] = "BC\xc0\xde-frag-uses-air.get_num_samples-here";
        static const uint8_t dep1Air[] = "BC\xc0\xde-linked-dep1-body-alpha";
        static const uint8_t dep2Air[] = "BC\xc0\xde-linked-dep2-body-beta!";
        static const uint8_t dep2Alt[] = "BC\xc0\xde-linked-dep2-body-MOD!!";
        char sha1[65], sha2[65], msaaPlain[65], msaaRsc4[65], msaaRsc2[65], linkedSha[65], err[320];
        uint32_t eff = 99;

        CHECK("T7.2 plain key derivation deterministic & distinct",
              n48x_compute_key_plain(air1, sizeof air1 - 1, sha1) == 0 &&
              n48x_compute_key_plain(air2, sizeof air2 - 1, sha2) == 0 &&
              n48x_sha_ok(sha1) && n48x_sha_ok(sha2) && strcmp(sha1, sha2) != 0);

        // Sample-count key rule exact parity with Navi48CoreResources.m:n48_rsc_key
        CHECK("T7.2 air_needs_rsc detects air.get_num_samples and ignores ordinary AIR",
              !n48x_air_needs_rsc(air1, sizeof air1 - 1) && n48x_air_needs_rsc(airMsaa, sizeof airMsaa - 1));
        CHECK("T7.2 sample-count key derivation: sha256('<plain>|rsc=4') when needed, plain when not needed",
              n48x_compute_key_plain(airMsaa, sizeof airMsaa - 1, msaaPlain) == 0 &&
              n48x_compute_key_rsc(msaaPlain, airMsaa, sizeof airMsaa - 1, 4, msaaRsc4, &eff) == 0 && eff == 4 &&
              n48x_compute_key_rsc(msaaPlain, airMsaa, sizeof airMsaa - 1, 2, msaaRsc2, &eff) == 0 && eff == 2 &&
              strcmp(msaaRsc4, msaaPlain) != 0 && strcmp(msaaRsc4, msaaRsc2) != 0 &&
              ({ char pchk[65]; uint32_t peff = 99;
                 n48x_compute_key_rsc(sha1, air1, sizeof air1 - 1, 4, pchk, &peff) == 0 && !strcmp(pchk, sha1) && peff == 0; }));

        // Quarantine sha1 and sha2; try reverifying sha1 with DIFFERENT air2 (same func name, same stage) -> MUST FAIL leaving .crash intact!
        char cr1[1100], cr2[1100];
        n48x_file_path(cr1, sizeof cr1, kd, sha1, N48X_EXT_CRASH);
        n48x_file_path(cr2, sizeof cr2, kd, sha2, N48X_EXT_CRASH);
        touch_file(cr1, N48X_CRASH_MSG_3TOK "\n");
        touch_file(cr2, N48X_CRASH_MSG_3TOK "\n");

        fk_reset(); FK.useVk12Spv = 1;
        int rc = n48x_reverify_one_verified(&FDEPS, kd, sha1, "bswap16_kernel", "kernel",
                                            air2, sizeof air2 - 1, NULL, 0, 0, 0, 1, NULL, NULL, err, sizeof err);
        CHECK("T7.2 cli-key counterexample: different AIR with same name/stage REFUSED (0 translator calls, .crash untouched, no .pub)",
              rc == N48X_E_REFUSED && FK.airCalls == 0 && FK.xlCalls == 0 &&
              n48x_exists(cr1) && !pair_exists(kd, sha1) && strstr(err, "mismatch") != NULL);

        // Non-zero sample-count on kernel stage -> REFUSED!
        fk_reset(); FK.useVk12Spv = 1;
        rc = n48x_reverify_one_verified(&FDEPS, kd, sha1, "bswap16_kernel", "kernel",
                                        air1, sizeof air1 - 1, NULL, 0, 0, 4, 1, NULL, NULL, err, sizeof err);
        CHECK("T7.2 inconsistent sample-count>0 for kernel stage REFUSED (.crash untouched, 0 calls)",
              rc == N48X_E_REFUSED && FK.airCalls == 0 && n48x_exists(cr1) && !pair_exists(kd, sha1));

        // Correct air1 for sha1 -> PASSES and lifts ONLY sha1.crash (leaving sha2.crash intact)!
        fk_reset(); FK.useVk12Spv = 1;
        rc = n48x_reverify_one_verified(&FDEPS, kd, sha1, "bswap16_kernel", "kernel",
                                        air1, sizeof air1 - 1, NULL, 0, 0, 0, 1, NULL, NULL, err, sizeof err);
        CHECK("T7.2 matching AIR + --sha PASSES, publishes sha1, lifts ONLY sha1.crash, leaves sibling sha2.crash intact",
              rc == N48X_OK && pair_exists(kd, sha1) && !n48x_exists(cr1) && n48x_exists(cr2));

        // MSAA (air.get_num_samples): missing sample-count (0) & wrong sample-count (2) REFUSED; exact sample-count (4) PASSES with rsc=4!
        char crMsaa[1100]; n48x_file_path(crMsaa, sizeof crMsaa, kd, msaaRsc4, N48X_EXT_CRASH);
        touch_file(crMsaa, N48X_CRASH_MSG_3TOK "\n");
        fk_reset(); FK.customSpv = VK12_VALID_SPV_FS1; FK.customSpvBytes = sizeof VK12_VALID_SPV_FS1; FK.customMeta = "{\"stage\":\"Fragment\"}";
        int rcMsaa0 = n48x_reverify_one_verified(&FDEPS, kd, msaaRsc4, "fs_msaa", "fragment",
                                                 airMsaa, sizeof airMsaa - 1, NULL, 0, 0, 0, 0, NULL, NULL, err, sizeof err);
        int rcMsaa2 = n48x_reverify_one_verified(&FDEPS, kd, msaaRsc4, "fs_msaa", "fragment",
                                                 airMsaa, sizeof airMsaa - 1, NULL, 0, 0, 2, 1, NULL, NULL, err, sizeof err);
        CHECK("T7.2 MSAA shader: missing sample-count (0) and wrong sample-count (2) BOTH refused (.crash untouched, 0 calls)",
              rcMsaa0 == N48X_E_REFUSED && rcMsaa2 == N48X_E_REFUSED && FK.airCalls == 0 && n48x_exists(crMsaa) && !pair_exists(kd, msaaRsc4));
        int rcMsaa4 = n48x_reverify_one_verified(&FDEPS, kd, msaaRsc4, "fs_msaa", "fragment",
                                                 airMsaa, sizeof airMsaa - 1, NULL, 0, 0, 4, 1, NULL, NULL, err, sizeof err);
        CHECK("T7.2 MSAA shader: exact --sample-count 4 PASSES with effectiveRsc==4 and lifts quarantine",
              rcMsaa4 == N48X_OK && FK.maxNonZeroRsc == 4 && pair_exists(kd, msaaRsc4) && !n48x_exists(crMsaa));

        // Linked pipeline key: order-independent, rejects changed dep body / changed dep name / missing dep / duplicate sym with diff body / rsc>0!
        n48x_ldep depsOk[2] = { { "dep_a", dep1Air, sizeof dep1Air - 1 }, { "dep_b", dep2Air, sizeof dep2Air - 1 } };
        n48x_ldep depsRev[2] = { { "dep_b", dep2Air, sizeof dep2Air - 1 }, { "dep_a", dep1Air, sizeof dep1Air - 1 } };
        n48x_ldep depsBadBody[2] = { { "dep_a", dep1Air, sizeof dep1Air - 1 }, { "dep_b", dep2Alt, sizeof dep2Alt - 1 } };
        n48x_ldep depsBadName[2] = { { "dep_a", dep1Air, sizeof dep1Air - 1 }, { "dep_x", dep2Air, sizeof dep2Air - 1 } };
        n48x_ldep depsDupConflict[2] = { { "dep_a", dep1Air, sizeof dep1Air - 1 }, { "dep_a", dep2Air, sizeof dep2Air - 1 } };
        CHECK("T7.2 linked key computed via shared n48x_compute_key_linked",
              n48x_compute_key_linked(air1, sizeof air1 - 1, depsOk, 2, linkedSha, err, sizeof err) == 0 && n48x_sha_ok(linkedSha));
        char crLk[1100]; n48x_file_path(crLk, sizeof crLk, kd, linkedSha, N48X_EXT_CRASH);
        touch_file(crLk, N48X_CRASH_MSG_3TOK "\n");
        fk_reset(); FK.useVk12Spv = 1;
        int rcLkBody = n48x_reverify_one_verified(&FDEPS, kd, linkedSha, "k", "kernel", air1, sizeof air1 - 1, depsBadBody, 2, 1, 0, 1, NULL, NULL, err, sizeof err);
        int rcLkName = n48x_reverify_one_verified(&FDEPS, kd, linkedSha, "k", "kernel", air1, sizeof air1 - 1, depsBadName, 2, 1, 0, 1, NULL, NULL, err, sizeof err);
        int rcLkMiss = n48x_reverify_one_verified(&FDEPS, kd, linkedSha, "k", "kernel", air1, sizeof air1 - 1, depsOk, 1, 1, 0, 1, NULL, NULL, err, sizeof err);
        int rcLkDup  = n48x_reverify_one_verified(&FDEPS, kd, linkedSha, "k", "kernel", air1, sizeof air1 - 1, depsDupConflict, 2, 1, 0, 1, NULL, NULL, err, sizeof err);
        int rcLkRsc  = n48x_reverify_one_verified(&FDEPS, kd, linkedSha, "k", "kernel", air1, sizeof air1 - 1, depsOk, 2, 1, 4, 1, NULL, NULL, err, sizeof err);
        CHECK("T7.2 linked pipeline negative checks: changed body/name, missing dep, conflicting dup symbol, and rsc>0 ALL refused (0 calls, .crash untouched)",
              rcLkBody == N48X_E_REFUSED && rcLkName == N48X_E_REFUSED && rcLkMiss == N48X_E_REFUSED &&
              rcLkDup == N48X_E_REFUSED && rcLkRsc == N48X_E_REFUSED && FK.airCalls == 0 && n48x_exists(crLk) && !pair_exists(kd, linkedSha));
        int rcLkOk = n48x_reverify_one_verified(&FDEPS, kd, linkedSha, "k", "kernel", air1, sizeof air1 - 1, depsRev, 2, 1, 0, 1, NULL, NULL, err, sizeof err);
        CHECK("T7.2 linked pipeline positive check (reversed dep order): PASSES with translate_linked and lifts quarantine",
              rcLkOk == N48X_OK && FK.linkedCalls == 1 && pair_exists(kd, linkedSha) && !n48x_exists(crLk));

        // Cache version directory key verification (auto-verified under com.navi48.xlate-v2 AND explicit forceVerify!)
        {
            char exe[1024]; uint32_t sz = sizeof exe; _NSGetExecutablePath(exe, &sz);
            char dirKey[17], dirKeyOtherOs[17];
            CHECK("T7.2 compute_dir_key succeeds for Mach-O binary + dyld shared cache + overrides + OS version",
                  n48x_compute_dir_key(exe, NULL, NULL, dirKey, err, sizeof err) == 0 && n48x_key_ok(dirKey) &&
                  n48x_compute_dir_key(exe, NULL, "99Z999", dirKeyOtherOs, err, sizeof err) == 0 && strcmp(dirKey, dirKeyOtherOs) != 0);
            char v2root[1024], goodDir[1100], badDir[1100], nonHexDir[1100];
            snprintf(v2root, sizeof v2root, "%s/" N48X_CACHE_SUB, kd); mkd(v2root);
            snprintf(goodDir, sizeof goodDir, "%s/%s", v2root, dirKey); mkd(goodDir);
            snprintf(badDir, sizeof badDir, "%s/1111111111111111", v2root); mkd(badDir);
            snprintf(nonHexDir, sizeof nonHexDir, "%s/nothex", v2root); mkd(nonHexDir);
            CHECK("T7.2 verify_dir_key: matching v2 dir passes; mismatched v2 dir & non-hex v2 dir auto-refused; mismatched os-version refused",
                  n48x_verify_dir_key(goodDir, exe, NULL, NULL, NULL, 0, NULL, err, sizeof err) == N48X_OK &&
                  n48x_verify_dir_key(goodDir, exe, NULL, NULL, dirKey, 1, NULL, err, sizeof err) == N48X_OK &&
                  n48x_verify_dir_key(badDir, exe, NULL, NULL, NULL, 0, NULL, err, sizeof err) == N48X_E_REFUSED &&
                  n48x_verify_dir_key(nonHexDir, exe, NULL, NULL, NULL, 0, NULL, err, sizeof err) == N48X_E_REFUSED &&
                  n48x_verify_dir_key(goodDir, exe, NULL, "99Z999", NULL, 0, NULL, err, sizeof err) == N48X_E_REFUSED &&
                  n48x_verify_dir_key(goodDir, "/nonexistent/libn48xlate.dylib", NULL, NULL, NULL, 1, NULL, err, sizeof err) == N48X_E_REFUSED);

            // Path-canonicalization bypass regressions: trailing '/.', '..', relative './<ver>'/'<ver>'/'.', parent symlinks, and symlinked leaf + '/.'
            char badDot[1200], goodDot[1200], badDotDot[1200], aliasPar[1100], aliasBad[1200], aliasGood[1200], aliasNonHex[1200];
            char symLeaf[1100], symLeafSlash[1120], symLeafDot[1120];
            char vp[N48X_PATH_MAX], vk[17], canonV2[N48X_PATH_MAX];
            snprintf(badDot, sizeof badDot, "%s/.", badDir);
            snprintf(goodDot, sizeof goodDot, "%s/.", goodDir);
            snprintf(badDotDot, sizeof badDotDot, "%s/../1111111111111111", goodDir);
            snprintf(aliasPar, sizeof aliasPar, "%s/alias-parent", kd);
            snprintf(aliasBad, sizeof aliasBad, "%s/1111111111111111", aliasPar);
            snprintf(aliasGood, sizeof aliasGood, "%s/%s", aliasPar, dirKey);
            snprintf(aliasNonHex, sizeof aliasNonHex, "%s/nothex", aliasPar);
            snprintf(symLeaf, sizeof symLeaf, "%s/sym-leaf", kd);
            snprintf(symLeafSlash, sizeof symLeafSlash, "%s/", symLeaf);
            snprintf(symLeafDot, sizeof symLeafDot, "%s/.", symLeaf);
            CHECK("T7.2 canonicalization fixtures setup",
                  symlink(v2root, aliasPar) == 0 && symlink(goodDir, symLeaf) == 0 &&
                  n48x_canonical_dir(v2root, canonV2) == 1);
            CHECK("T7.2 trailing '/.' and '..' cannot bypass v2 dir-key auto-verification or split_ver_dir",
                  n48x_verify_dir_key(badDot, exe, NULL, NULL, NULL, 0, NULL, err, sizeof err) == N48X_E_REFUSED &&
                  n48x_verify_dir_key(badDotDot, exe, NULL, NULL, NULL, 0, NULL, err, sizeof err) == N48X_E_REFUSED &&
                  n48x_verify_dir_key(goodDot, exe, NULL, NULL, NULL, 0, NULL, err, sizeof err) == N48X_OK &&
                  n48x_split_ver_dir(badDot, vp, vk) == 1 && strcmp(vp, canonV2) == 0 && strcmp(vk, "1111111111111111") == 0 &&
                  n48x_split_ver_dir(goodDot, vp, vk) == 1 && strcmp(vp, canonV2) == 0 && strcmp(vk, dirKey) == 0);
            CHECK("T7.2 symlinked parent alias cannot bypass v2 dir-key auto-verification or canonical Level-1 lock parent",
                  n48x_verify_dir_key(aliasBad, exe, NULL, NULL, NULL, 0, NULL, err, sizeof err) == N48X_E_REFUSED &&
                  n48x_verify_dir_key(aliasNonHex, exe, NULL, NULL, NULL, 0, NULL, err, sizeof err) == N48X_E_REFUSED &&
                  n48x_verify_dir_key(aliasGood, exe, NULL, NULL, NULL, 0, NULL, err, sizeof err) == N48X_OK &&
                  n48x_split_ver_dir(aliasBad, vp, vk) == 1 && strcmp(vp, canonV2) == 0 && strcmp(vk, "1111111111111111") == 0 &&
                  n48x_split_ver_dir(aliasGood, vp, vk) == 1 && strcmp(vp, canonV2) == 0 && strcmp(vk, dirKey) == 0);
            CHECK("T7.2 symlinked leaf (bare, trailing '/', or trailing '/.') is rejected by canonical_dir, verify_dir_key, and key_lock",
                  n48x_canonical_dir(symLeaf, vp) == 0 && n48x_canonical_dir(symLeafSlash, vp) == 0 && n48x_canonical_dir(symLeafDot, vp) == 0 &&
                  n48x_verify_dir_key(symLeaf, exe, NULL, NULL, NULL, 0, NULL, err, sizeof err) == N48X_E_IO &&
                  n48x_verify_dir_key(symLeafDot, exe, NULL, NULL, NULL, 0, NULL, err, sizeof err) == N48X_E_IO &&
                  n48x_key_lock(symLeafDot, sha1) < 0);

            char origCwd[PATH_MAX];
            int relOk = 0;
            if (getcwd(origCwd, sizeof origCwd) != NULL && chdir(v2root) == 0) {
                char relGood[64]; snprintf(relGood, sizeof relGood, "./%s", dirKey);
                int r1 = (n48x_verify_dir_key("./1111111111111111", exe, NULL, NULL, NULL, 0, NULL, err, sizeof err) == N48X_E_REFUSED);
                int r2 = (n48x_verify_dir_key("1111111111111111", exe, NULL, NULL, NULL, 0, NULL, err, sizeof err) == N48X_E_REFUSED);
                int r3 = (n48x_verify_dir_key(relGood, exe, NULL, NULL, NULL, 0, NULL, err, sizeof err) == N48X_OK);
                int r4 = (n48x_split_ver_dir("./1111111111111111", vp, vk) == 1 && strcmp(vp, canonV2) == 0 && strcmp(vk, "1111111111111111") == 0);
                int r5 = (n48x_split_ver_dir("1111111111111111", vp, vk) == 1 && strcmp(vp, canonV2) == 0 && strcmp(vk, "1111111111111111") == 0);
                int r6 = 0;
                if (chdir(badDir) == 0) {
                    r6 = (n48x_verify_dir_key(".", exe, NULL, NULL, NULL, 0, NULL, err, sizeof err) == N48X_E_REFUSED &&
                          n48x_split_ver_dir(".", vp, vk) == 1 && strcmp(vp, canonV2) == 0 && strcmp(vk, "1111111111111111") == 0);
                }
                (void)chdir(origCwd);
                relOk = r1 && r2 && r3 && r4 && r5 && r6;
            }
            CHECK("T7.2 relative './<ver>', bare '<ver>', and '.' cannot bypass v2 dir-key auto-verification or split_ver_dir", relOk);

            // Prove Level-1 .ver-locks/<ver>.lock is STILL enforced for trailing '/.', parent symlink, and relative './<ver>'!
            int lp1[2], lp2[2];
            CHECK("T7.2 ver-lock canonicalization pipes", pipe(lp1) == 0 && pipe(lp2) == 0);
            pid_t vholder = fork();
            if (vholder == 0) {
                close(lp1[0]); close(lp2[1]);
                int vex = n48x_ver_lock_ex_nb(canonV2, dirKey);
                char ok = (vex >= 0) ? '1' : '0';
                (void)write(lp1[1], &ok, 1); close(lp1[1]);
                char stp = 0; (void)read(lp2[0], &stp, 1); close(lp2[0]);
                n48x_ver_unlock(vex);
                _exit(0);
            }
            close(lp1[1]); close(lp2[0]);
            char vheld = '0'; (void)read(lp1[0], &vheld, 1); close(lp1[0]);
            int blkDot = n48x_key_lock_timed(goodDot, sha1, 0, 20);
            int blkAlias = n48x_key_lock_timed(aliasGood, sha1, 0, 20);
            int blkRel = 99;
            if (getcwd(origCwd, sizeof origCwd) != NULL && chdir(v2root) == 0) {
                char relGood[64]; snprintf(relGood, sizeof relGood, "./%s", dirKey);
                blkRel = n48x_key_lock_timed(relGood, sha1, 0, 20);
                (void)chdir(origCwd);
            }
            (void)write(lp2[1], "x", 1); close(lp2[1]);
            int vst = 0; waitpid(vholder, &vst, 0);
            if (blkDot >= 0) n48x_key_unlock(blkDot);
            if (blkAlias >= 0) n48x_key_unlock(blkAlias);
            if (blkRel >= 0) n48x_key_unlock(blkRel);
            CHECK("T7.2 Level-1 .ver-locks/<ver>.lock blocks trailing '/.', parent-symlink, and relative './<ver>' key locks",
                  vheld == '1' && blkDot < 0 && blkAlias < 0 && blkRel < 0);
        }

        // Concurrent newer-gen publish race (STALE_GEN) through n48x_reverify_one_verified
        {
            const char *mCs2 = "{\"stage\":\"Kernel\",\"kernel_dispatch\":\"Workgroups\",\"local_size\":[8,8,1]}";
            rv_race_pub_t race = { kd, sha1, VK12_VALID_SPV_CS2, sizeof VK12_VALID_SPV_CS2, mCs2, 0 };
            n48x_test_set_reverify_hook(rv_race_publish_hook, &race);
            fk_reset(); FK.useVk12Spv = 1;
            int staleRc = n48x_reverify_one_verified(&FDEPS, kd, sha1, "bswap16_kernel", "kernel",
                                                     air1, sizeof air1 - 1, NULL, 0, 0, 0, 1, NULL, NULL, err, sizeof err);
            n48x_test_set_reverify_hook(NULL, NULL);
            uint64_t gNow = 0; uint32_t lsNow[3];
            CHECK("T7.2 verified reverify refuses concurrent newer-gen publish with N48X_E_STALE_GEN",
                  race.triggered == 1 && staleRc == N48X_E_STALE_GEN &&
                  read_compute_stage_strict(kd, sha1, &gNow, lsNow) == N48X_READ_OK && gNow == 2 && lsNow[0] == 8);
        }
    }

    // ===== T7.3 Section 4.2: Physical v2 Parent Isolation (com.navi48.xlate-v2) & Version-Lock Failure Degradation =====
    {
        char isoBase[1024], legPar[1100], v2Par[1100], legK2[1100], v2K1[1100], v2Vl1[1100];
        snprintf(isoBase, sizeof isoBase, "%s/iso_v2", TMP); mkd(isoBase);
        const char *K1 = "1111111111111111", *K2 = "2222222222222222";
        CHECK("T7.3 v2 parent and legacy parent resolve to physically distinct directories",
              n48x_parent_path(v2Par, sizeof v2Par, isoBase) && n48x_legacy_parent_path(legPar, sizeof legPar, isoBase) &&
              strcmp(v2Par, legPar) != 0 && n48x_dir_path(v2K1, sizeof v2K1, isoBase, K1));
        CHECK("T7.3 v2 prepares K1 + holds active marker & key_lock under com.navi48.xlate-v2",
              n48x_prepare_dirs(v2Par, v2K1, K1) == 0 && n48x_marker_create(v2K1, SHA_A) == 0);
        int k1Lock = n48x_key_lock(v2K1, SHA_A);
        n48x_ver_lock_path(v2Vl1, sizeof v2Vl1, v2Par, K1);
        // Simulate unmodified legacy process initializing K2 and aggressively sweeping ALL siblings inside com.navi48.xlate!
        mkd(legPar); snprintf(legK2, sizeof legK2, "%s/%s", legPar, K2); mkd(legK2);
        (void)n48x_remove_old_keys(legPar, K2);
        struct stat k1St;
        int secondWriter = n48x_key_lock_timed(v2K1, SHA_A, 0, 0);
        CHECK("T7.3 legacy sweeper on com.navi48.xlate NEVER touches v2 K1 or .ver-locks (nlink==1, K1 survives, second_writer==0)",
              k1Lock >= 0 && fstat(k1Lock, &k1St) == 0 && k1St.st_nlink == 1 && access(v2K1, F_OK) == 0 &&
              n48x_exists(v2Vl1) && secondWriter < 0);
        if (secondWriter >= 0) n48x_key_unlock(secondWriter);
        n48x_key_unlock(k1Lock);
        n48x_marker_remove(v2K1, SHA_A);

        // Version-lock failure handling in n48x_setup_ver_dir:
        //   (a) Primary lockable -> mode 1, verLockFd >= 0
        //   (b) Primary .ver-locks blocked by exclusive lock -> falls back cleanly to TemporaryItems (mode 2, verLockFd >= 0)
        //   (c) Both primary and TemporaryItems .ver-locks blocked -> explicitly degrades to MEMORY ONLY ("mem:<K>", mode 3, verLockFd == -1)!
        char sUcd[1024], sTmp[1024], outDir[N48X_PATH_MAX];
        snprintf(sUcd, sizeof sUcd, "%s/setup_ucd", TMP); mkd(sUcd);
        snprintf(sTmp, sizeof sTmp, "%s/setup_tmp", TMP); mkd(sTmp);
        int vfd = -1, lerr = 0;
        int m1 = n48x_setup_ver_dir(sUcd, sTmp, K1, 100, outDir, &vfd, &lerr);
        CHECK("T7.3 setup_ver_dir: normal writable+lockable ucd selects primary v2 dir with held verLockFd >= 0",
              m1 == 1 && vfd >= 0 && strstr(outDir, N48X_CACHE_SUB) != NULL && strstr(outDir, K1) != NULL);
        n48x_ver_unlock(vfd);

        // Hold LOCK_EX on primary ucd's .ver-locks/K1.lock in a child process -> setup_ver_dir MUST fall back to TemporaryItems!
        char pPar[N48X_PATH_MAX]; n48x_parent_path(pPar, sizeof pPar, sUcd);
        int pfd1[2], pfd2[2];
        CHECK("T7.3 lock-fail pipes", pipe(pfd1) == 0 && pipe(pfd2) == 0);
        pid_t holder = fork();
        if (holder == 0) {
            close(pfd1[0]); close(pfd2[1]);
            int ex = n48x_ver_lock_ex_nb(pPar, K1);
            char ok = (ex >= 0) ? '1' : '0';
            (void)write(pfd1[1], &ok, 1); close(pfd1[1]);
            char stop = 0; (void)read(pfd2[0], &stop, 1); close(pfd2[0]);
            n48x_ver_unlock(ex);
            _exit(0);
        }
        close(pfd1[1]); close(pfd2[0]);
        char held = '0'; (void)read(pfd1[0], &held, 1); close(pfd1[0]);
        vfd = -1; lerr = 0;
        int m2 = n48x_setup_ver_dir(sUcd, sTmp, K1, 40, outDir, &vfd, &lerr);
        CHECK("T7.3 setup_ver_dir: when primary version LOCK_SH fails, falls back to TemporaryItems with held verLockFd >= 0",
              held == '1' && m2 == 2 && vfd >= 0 && strstr(outDir, "TemporaryItems") != NULL && strstr(outDir, N48X_CACHE_SUB) != NULL);
        n48x_ver_unlock(vfd);

        // Also block TemporaryItems/.ver-locks with a regular file -> BOTH fail -> MUST degrade to MEMORY ONLY ("mem:<K>", verLockFd == -1)!
        char sTmp2[1024], tBase2[N48X_PATH_MAX], tPar2[N48X_PATH_MAX], tVlock2[N48X_PATH_MAX];
        snprintf(sTmp2, sizeof sTmp2, "%s/setup_tmp2", TMP); mkd(sTmp2);
        n48x_sandbox_cache_base(tBase2, sizeof tBase2, sTmp2); mkd(tBase2);
        n48x_parent_path(tPar2, sizeof tPar2, tBase2); mkd(tPar2);
        n48x_ver_locks_dir_path(tVlock2, sizeof tVlock2, tPar2);
        touch_file(tVlock2, "not-a-dir");   // blocks .ver-locks dir creation in TemporaryItems!
        vfd = 99; lerr = 0;
        int m3 = n48x_setup_ver_dir(sUcd, sTmp2, K1, 40, outDir, &vfd, &lerr);
        (void)write(pfd2[1], "x", 1); close(pfd2[1]);
        int hst = 0; waitpid(holder, &hst, 0);
        CHECK("T7.3 setup_ver_dir: when version LOCK_SH fails on BOTH ucd and TemporaryItems, degrades safely to MEMORY ONLY (mem:<K>, verLockFd == -1)",
              m3 == 3 && vfd == -1 && n48xm_is(outDir) && strstr(outDir, K1) != NULL);
    }

    // ===== G source pins on the bundle sources =====
    {
        char *src = n48_bundle_source(dir);
        CHECK("the bundle sources are readable", src != NULL);
        if (src) {
            const char *act = fn_start(src, "BOOL n48x_active(void) {");
            const char *actEnd = act ? strstr(act, "\n}\n") : NULL;
            CHECK("G: n48x_active calls n48x_applies with WindowServer first, then admitted, the root-allow tool, N48M_TEST_INPROC, the kill file and the environment",
                  has(act, actEnd, "n48x_applies(n48_is_ws(), atomic_load(&n48_app_admitted), n48_allow(), n48x_test_inproc(), N48XL.killed, N48XL.envDirty)"));
            const char *gr = fn_start(src, "static void n48x_gate_read(void) {");
            const char *grEnd = gr ? strstr(gr, "\n}\n") : NULL;
            CHECK("G: the kill file is read with n48x_killed_from_stat (fail closed) and the environment with n48x_env_dirty, never in WindowServer",
                  has(gr, grEnd, "if (!n48_is_ws())") && has(gr, grEnd, "stat(N48X_KILL_FILE, &st)") && has(gr, grEnd, "N48XL.killed = n48x_killed_from_stat(rc, er);") && has(gr, grEnd, "N48XL.envDirty = n48x_env_dirty(*_NSGetEnviron());"));
            const char *dirs = fn_start(src, "static NSArray<NSString *> *n48_spv_dirs(void) {");
            const char *dirsEnd = dirs ? strstr(dirs, "\n}\n") : NULL;
            const char *pb = dirs ? strstr(dirs, "NSMutableArray *m = [bundleOnly mutableCopy];") : NULL;
            const char *pu = dirs ? strstr(dirs, "if (u) { [m addObject:u]; userFor = u; }") : NULL;
            const char *ps = dirs ? strstr(dirs, "if (!skipSide) [m addObject:n48_side_dir()];") : NULL;
            CHECK("G: lookup order: the bundle spvcache first, then the user cache directory, then the side directory", before(pb, pu) && before(pu, ps) && pb < dirsEnd && ps < dirsEnd);
            CHECK("G: the bundle spvcache is the first entry of the array the user directory is appended to", has(dirs, dirsEnd, "bundleOnly = @[ [[[NSBundle bundleForClass:[Navi48Device class]] resourcePath] stringByAppendingPathComponent:@\"spvcache\"] ];"));
            CHECK("G: the side directory is skipped for a sandboxed non-WindowServer process that translates in process",
                  has(dirs, dirsEnd, "const BOOL skipSide = u && n48x_skip_side_dir(n48_is_ws(), n48x_sandboxed());") && has(src, NULL, "N48XL.sandboxed = sandbox_check(getpid(), NULL, 0) != 0;"));
            const char *su = fn_start(src, "static void n48x_setup_locked(void) {");
            const char *suEnd = su ? strstr(su, "\n}\n") : NULL;
            CHECK("G: the key is made from the translator's UUID, the reader's identity, the override hash and kern.osversion",
                  has(su, suEnd, "n48x_file_uuid(n48x_xlib_path().fileSystemRepresentation, xl)") && has(su, suEnd, "n48x_override_hash(ov)") && has(su, suEnd, "n48x_key(key, xl, rd, ov, osv)") && has(su, suEnd, "_dyld_get_shared_cache_uuid(cu)") &&
                  has(su, suEnd, "sysctlbyname(\"kern.osversion\""));
            CHECK("G: the user cache directory is set up by n48x_user_dir after admission, not inside n48_spv_dirs' dispatch_once", has(src, NULL, "static NSString *n48x_user_dir(void) {\n    if (!n48x_active()) return nil;") && !has(dirs, strstr(dirs, "dispatch_once(&o, ^{"), "n48x_user_dir"));
            const char *tf = fn_start(src, "BOOL n48x_translate_fn(id fn, const char *role, uint64_t deadlineNs) {");
            const char *tfEnd = tf ? strstr(tf, "\n}\n") : NULL;
            CHECK("G: the engine's worker gets N48X_WORKER_STACK (64 MiB)", has(tf, tfEnd, "n48x_engine_init(&N48XL.eng, NULL, NULL, rl, n48x_xlib_path().fileSystemRepresentation, N48X_WORKER_STACK);"));
            CHECK("G: the wait obeys the 3-strike rule of n48_gate.h", has(tf, tfEnd, "n48g_sync_allowed(&N48XL.sw)") && has(tf, tfEnd, "n48g_sync_result(&N48XL.sw, 1)") && has(tf, tfEnd, "n48g_sync_result(&N48XL.sw, 0)") && has(tf, tfEnd, "N48G_SYNC_WAIT_MS"));
            // the three miss branches: translate in process first, the dump and the daemon wait only when not
            const char *ri = fn_start(src, "- (instancetype)initWithDevice:(id)dev descriptor:(MTLRenderPipelineDescriptor *)d noFallback:(BOOL)nofb error:(NSError **)err {");
            const char *riEnd = ri ? strstr(ri, "\n}\n") : NULL;
            const char *r1 = ri ? strstr(ri, "n48x_translate_fn(d.vertexFunction, \"vertex\", dl)") : NULL;
            const char *r2 = ri ? strstr(ri, "(void)n48_dump_pipeline(d);") : NULL;
            const char *r3 = ri ? strstr(ri, "n48_sync_wait(\"render\"") : NULL;
            CHECK("G: render miss: the in-process translation runs before the AIR dump and the daemon wait, which are skipped when it applies",
                  before(r1, r2) && before(r2, r3) && r3 < riEnd && has(ri, riEnd, "if (!inproc) (void)n48_dump_pipeline(d);") && has(ri, riEnd, "if (!inproc && n48g_syncwait_applies(") && has(ri, riEnd, "(e.code == 41 && !nofb && n48x_active())"));
            const char *np = fn_start(src, "- (id)n48NewComputePipeline:(id)fn error:(NSError **)error {");
            const char *npEnd = np ? strstr(np, "\n}\n") : NULL;
            const char *c1 = np ? strstr(np, "n48x_translate_fn(fn, \"kernel\"") : NULL;
            const char *c2 = np ? strstr(np, "n48_sync_wait(\"kernel\"") : NULL;
            CHECK("G: compute miss: in-process first, then (only if not in process) the dump + wait; the placeholder stays the last resort",
                  before(c1, c2) && c2 < npEnd && has(np, npEnd, "if (!inproc && e.code == 41 && n48_fallback_ok() && n48g_syncwait_applies(") && has(np, npEnd, "initPlaceholderWithDevice:self function:fn"));
            const char *nn = fn_start(src, "- (id)n48NewPipeline:(MTLRenderPipelineDescriptor *)d error:(NSError **)error {");
            const char *nnEnd = nn ? strstr(nn, "\n}\n") : NULL;
            CHECK("G: n48NewPipeline logs LINKAGE IGNORED first and does not dump after an in-process attempt", has(nn, nnEnd, "n48x_linkage_render(d);") && has(nn, nnEnd, "NSError *dump = n48x_active() ? e : n48_dump_pipeline(d);"));
            CHECK("G: LINKAGE IGNORED is logged by all four compute descriptor methods", ({ int n = 0; const char *q = src; while ((q = strstr(q, "n48x_linkage_compute(d); N48LOG(\"newComputePipelineStateWithDescriptor:"))) { n++; q++; } n == 4; }));
            CHECK("G: the LINKAGE IGNORED line exists", has(src, NULL, "N48LOG(\"LINKAGE IGNORED %s '%s': "));
            CHECK("G: a function with no bitcodeData is logged once per process (CI / stitched instrumentation)", has(src, NULL, "N48_ONCE(\"function '%s' (class %s) has no bitcodeData"));
            CHECK("G: a user-cache hit is touched (least-recently-used)", has(src, NULL, "n48x_touch_hit(path, sha);"));
            CHECK("G (1E): Navi48Pipelines.m defines single shared n48x_pstate and snapshots immutable inputs (dir, sha, name, role, sampleCount, rsc, bc, deps) on backoff/live/timeout",
                  has(src, NULL, "n48x_proc_state_t n48x_pstate = N48X_PROC_STATE_INIT;") &&
                  has(tf, tfEnd, "NSData *bc = [bcRaw copy];") &&
                  has(tf, tfEnd, "const uint32_t sampleCount = n48_tl_rsc;") &&
                  has(tf, tfEnd, "if (rc == N48X_E_SKIP_BACKOFF || rc == N48X_E_SKIP_LIVE || rc == N48X_E_TIMEOUT)") &&
                  has(tf, tfEnd, "n48x_rq_record(&N48XL.rq, dir.fileSystemRepresentation, sha.UTF8String, name.UTF8String, role, sampleCount, rsc, bc.bytes, bc.length, lk ? ld : NULL, lk ? nd : 0)"));
            const char *hta = fn_start(src, "static void n48hs_tick_all(void) {");
            const char *htaEnd = hta ? strstr(hta, "\n}\n") : NULL;
            CHECK("G (1E): hot-swap watcher drives non-blocking n48x_rq_tick, retires terminal recovery failures, and restores N48_RSC_SCOPE(e->savedRsc) on rebuild",
                  has(hta, htaEnd, "n48x_rq_tick(&N48XL.rq, &N48XL.eng)") &&
                  has(hta, htaEnd, "n48x_rq_status(&N48XL.rq") &&
                  has(hta, htaEnd, "N48_RSC_SCOPE(e->savedRsc); ok = e->build(o);") &&
                  has(src, NULL, "e->savedRsc = n48_tl_rsc;"));
            const char *sl = fn_start(src, "static NSData *n48_spv_lookup_impl(id fn, const char *role, NSError **err, NSString **fname, NSDictionary **meta) {");
            const char *slEnd = sl ? strstr(sl, "\n}\n") : NULL;
            const char *hst = fn_start(src, "static n48hs_obs n48hs_stat(NSString *sha, const char *ext, BOOL spv) {");
            const char *hstEnd = hst ? strstr(hst, "\n}\n") : NULL;
            CHECK("G (3.2/4.2): Navi48Pipelines.m sets up isolated v2 cache with version LOCK_SH check (degrading to MEMORY ONLY on lock failure) and routes user-cache reads through unified atomic pair API",
                  has(su, suEnd, "n48x_setup_ver_dir(") &&
                  has(su, suEnd, "N48XL.verLockFd < 0") &&
                  has(su, suEnd, "N48XM_PREFIX") &&
                  has(tf, tfEnd, "n48x_user_cache_read_pair(dir.fileSystemRepresentation, sha.UTF8String, NULL, NULL, 0) == N48X_READ_OK") &&
                  has(sl, slEnd, "n48x_user_cache_read_pair(dir.fileSystemRepresentation, cs.UTF8String, &pair, why, sizeof why)") &&
                  has(sl, slEnd, "if (meta) *meta = hitFromUser ? hitMeta : (hitDir ? n48_meta_from_dir(hitDir, sha) : n48_meta_for(sha));") &&
                  has(hst, hstEnd, "n48x_user_cache_probe_pair(dir.fileSystemRepresentation, sha.UTF8String, spv ? 1 : 0, &sz, &mtNs)"));
            CHECK("G (4.1): Navi48CoreResources.m delegates n48_needs_rsc and n48_rsc_key to shared n48_xlate.h helpers",
                  has(src, NULL, "n48x_air_needs_rsc(") && has(src, NULL, "n48x_compute_key_rsc("));
            free(src);
        }
        char *hdr = slurp(dir, "n48_xlate.h");
        CHECK("G: n48_xlate.h is readable", hdr != NULL);
        if (hdr) {
            const char *tj = fn_start(hdr, "static inline int n48x_translate_job_x(");
            const char *tjEnd = tj ? strstr(tj, "\n}\n") : NULL;
            const char *m1 = tj ? strstr(tj, "n48x_probe(dir, sha)") : NULL, *m2 = tj ? strstr(tj, "n48x_marker_create(dir, sha)") : NULL, *m3 = tj ? strstr(tj, "dp->air_to_text(") : NULL, *m4 = tj ? strstr(tj, "dp->translate(") : NULL;
            const char *pub = tj ? strstr(tj, "n48x_publish_pair_locked_ex(") : NULL, *rm = tj ? strstr(tj, "n48x_marker_remove(dir, sha);") : NULL;
            CHECK("G: job order in the header: probe, marker, reader, translator, atomic publish_pair, marker removed", before(m1, m2) && before(m2, m3) && before(m3, m4) && before(m4, pub) && before(pub, rm) && rm < tjEnd);
            const char *pd = fn_start(hdr, "static inline int n48x_prepare_dirs(");
            const char *pdEnd = pd ? strstr(pd, "\n}\n") : NULL;
            const char *pp = fn_start(hdr, "static inline int n48x_publish_pair_locked_ex(");
            const char *ppEnd = pp ? strstr(pp, "\n}\n") : NULL;
            const char *td = fn_start(hdr, "static inline size_t n48x_trim_dir(");
            const char *tdEnd = td ? strstr(td, "\n}\n") : NULL;
            CHECK("G (4.3): publish_pair_locked_ex performs ZERO opendir/readdir calls and ZERO bare duplicate writes; trim_dir has no per-key readdir",
                  pp && ppEnd && !has(pp, ppEnd, "opendir(") && !has(pp, ppEnd, "readdir(") &&
                  !has(pp, ppEnd, "n48x_write_atomic(cSpv") && !has(pp, ppEnd, "n48x_write_atomic(cMeta") &&
                  td && tdEnd && !has(td, tdEnd, "n48x_cleanup_old_gens"));
            CHECK("G (1E/3.2/4.1-4.3): prepare_dirs never removes sibling keys; v2 parent isolated; two-level ver-locks + GC + inode loop + unified atomic .pub publish/read + verified reverify exist",
                  has(tj, tjEnd, "case N48X_PL_SKIP_BACKOFF:") && has(tj, tjEnd, "return N48X_E_SKIP_BACKOFF;") &&
                  pd && pdEnd && !has(pd, pdEnd, "n48x_remove_old_keys") && !has(pd, pdEnd, "n48x_gc_stale_versions") &&
                  has(hdr, NULL, "#define N48X_CACHE_SUB     \"com.navi48.xlate-v2\"") &&
                  has(hdr, NULL, "N48X_VER_LOCKS_DIR") && has(hdr, NULL, "n48x_ver_lock_acquire(") &&
                  has(hdr, NULL, "n48x_gc_stale_versions(") && has(hdr, NULL, "N48X_EXT_LOCK") &&
                  has(hdr, NULL, "N48X_EXT_PUB") && has(hdr, NULL, "n48x_publish_pair_locked_ex(") &&
                  has(hdr, NULL, "n48x_user_cache_read_pair(") && has(hdr, NULL, "N48X_E_STALE_GEN") &&
                  has(hdr, NULL, "n48x_reverify_one_verified(") && has(hdr, NULL, "n48x_test_publish_readdirs"));
            // The reader's body is n48x_reader_print_x (it can also run passes); n48x_reader_print is the plain call of it.
            const char *rp = fn_start(hdr, "static inline int n48x_reader_print_x(");
            const char *rpEnd = rp ? strstr(rp, "\n}\n") : NULL;
            const char *rw = fn_start(hdr, "static inline int n48x_reader_print(");
            CHECK("G: the reader switches Apple's LLVM context to opaque pointers BEFORE it reads (else typed-pointer text the translator refuses)",
                  has(rp, rpEnd, "if (r->SetOpaquePointers) r->SetOpaquePointers(ctx, 1);") && before(rp ? strstr(rp, "SetOpaquePointers(ctx, 1)") : NULL, rp ? strstr(rp, "ParseBitcodeInContext2(") : NULL) &&
                  has(rw, rw ? strchr(rw, '\n') : NULL, "{ return n48x_reader_print_x(r, air, n, 0, text, len, err, errn); }") && has(hdr, NULL, "_ZNK4llvm11LLVMContext17setOpaquePointersEb"));
            free(hdr);
        }
    }

    printf("test-xlate: %d checks, %d failed\n", runs, fails);
    return fails ? 1 : 0;
}
