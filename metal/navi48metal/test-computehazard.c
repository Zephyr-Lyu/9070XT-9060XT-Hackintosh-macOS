// test-computehazard.c: host unit test of n48_computehazard.h (write-hazard-tracked compute barriers).
#include <stdio.h>
#include <string.h>
#include "n48_computehazard.h"
#include "n48_m59.h"
#include "n48_test_source.h"

static int fails;
#define CHECK(name, cond, ...) do { int ok_ = (cond); printf("%s %s: ", ok_ ? "ok  " : "FAIL", name); printf(__VA_ARGS__); printf("\n"); if (!ok_) fails++; } while (0)

// Exact 00d8251 single-set tracker (before dual-set indirectWritten / indirectSaturated fix),
// kept here solely to prove the old X,Y -> Y -> indirect X,Z counterexample fails on 00d8251.
typedef struct {
    uint64_t written[N48CH_MAX]; uint32_t nWritten;
    uint64_t read[N48CH_MAX];    uint32_t nRead;
    bool dirty, saturated;
    uint64_t dispatches, computeBarriers, fullBarriers, skipped;
} n48ch_old00d8251;

static void old00d8251_init(n48ch_old00d8251 *t) { memset(t, 0, sizeof *t); }
static void old00d8251_reset(n48ch_old00d8251 *t) { t->nWritten = 0; t->nRead = 0; t->dirty = false; t->saturated = false; }
static int old00d8251_pre_dispatch(n48ch_old00d8251 *t, const n48ch_access *a) {
    bool haz = false;
    if (t->dirty) {
        if (t->saturated || a->over) haz = true;
        else {
            const uint32_t nw = n48ch_acc_writes(a), nr = a->n - nw;
            if (t->nWritten + nw > N48CH_MAX || t->nRead + nr > N48CH_MAX) haz = true;
            for (uint32_t i = 0; !haz && i < a->n; i++) {
                if (n48ch_in(t->written, t->nWritten, a->h[i])) haz = true;
                if (a->w[i] && n48ch_in(t->read, t->nRead, a->h[i])) haz = true;
            }
        }
    }
    if (haz) { t->nWritten = 0; t->nRead = 0; t->saturated = false; t->computeBarriers++; }
    else if (t->dirty) t->skipped++;
    t->dirty = true; t->dispatches++;
    if (a->over) { t->saturated = true; return haz ? 1 : 0; }
    for (uint32_t i = 0; i < a->n; i++) {
        uint64_t *v = a->w[i] ? t->written : t->read;
        uint32_t *n = a->w[i] ? &t->nWritten : &t->nRead;
        if (n48ch_in(v, *n, a->h[i])) continue;
        if (*n >= N48CH_MAX) { t->saturated = true; continue; }
        v[(*n)++] = a->h[i];
    }
    return haz ? 1 : 0;
}

static int covers_indirect(int emitted, bool indirect) {
    n48ch_masks m = n48ch_barrier_masks(indirect);
    return emitted && (m.dstStage & N48CH_STAGE_DRAW_INDIRECT) && (m.dstAccess & N48CH_ACCESS_INDIRECT_COMMAND_READ);
}

// Isolated mock Vulkan command recorder mirroring Navi48ComputeBlit.m tracked dispatch + endEncoding paths.
#define MOCK_VK_STAGE_ALL_COMMANDS  0x00010000u
#define MOCK_VK_ACCESS_MEMORY_READ  0x00008000u
#define MOCK_VK_ACCESS_MEMORY_WRITE 0x00010000u
#define MOCK_VK_BUF_USAGE_INDIRECT  0x00000100u

typedef struct {
    int kind; // 1 = barrier, 2 = vkCmdDispatch, 3 = n48_DispatchIndirect
    uint32_t srcStage, dstStage, srcAccess, dstAccess;
    uint64_t indirectBuf, indirectOff;
    uint32_t gx, gy, gz;
} mock_vk_cmd;

typedef struct {
    mock_vk_cmd cmds[32];
    uint32_t n;
    uint32_t indirectCalls;
} mock_vk_rec;

static void mock_vkCmdPipelineBarrier(mock_vk_rec *r, uint32_t srcStage, uint32_t dstStage, uint32_t srcAccess, uint32_t dstAccess) {
    if (r->n < 32) r->cmds[r->n++] = (mock_vk_cmd){ .kind = 1, .srcStage = srcStage, .dstStage = dstStage, .srcAccess = srcAccess, .dstAccess = dstAccess };
}
static void mock_n48_full_barrier(mock_vk_rec *r) {
    mock_vkCmdPipelineBarrier(r, MOCK_VK_STAGE_ALL_COMMANDS, MOCK_VK_STAGE_ALL_COMMANDS,
                              MOCK_VK_ACCESS_MEMORY_READ | MOCK_VK_ACCESS_MEMORY_WRITE,
                              MOCK_VK_ACCESS_MEMORY_READ | MOCK_VK_ACCESS_MEMORY_WRITE);
}
static void mock_vkCmdDispatch(mock_vk_rec *r, uint32_t gx, uint32_t gy, uint32_t gz) {
    if (r->n < 32) r->cmds[r->n++] = (mock_vk_cmd){ .kind = 2, .gx = gx, .gy = gy, .gz = gz };
}
static void mock_n48_DispatchIndirect(mock_vk_rec *r, uint64_t buf, uint64_t off) {
    r->indirectCalls++;
    if (r->n < 32) r->cmds[r->n++] = (mock_vk_cmd){ .kind = 3, .indirectBuf = buf, .indirectOff = off };
}

typedef struct {
    int mode; unsigned pcSize; int noop; int hasPipeline;
} mock_pso;

typedef struct {
    uint64_t vkBuf; uint64_t len; uint32_t usage; uint32_t cpuWords[4];
} mock_buf;

static int mock_encode_direct(N48ComputeHazardTracker *ch, mock_vk_rec *rec, const mock_pso *pso, const n48ch_access *acc, uint32_t gx) {
    if (pso->noop || !pso->hasPipeline || pso->mode != 0 || !gx) return 0;
    if (n48ch_pre_dispatch(ch, acc)) {
        const n48ch_masks m = n48ch_barrier_masks(acc->indirect);
        mock_vkCmdPipelineBarrier(rec, m.srcStage, m.dstStage, m.srcAccess, m.dstAccess);
    }
    mock_vkCmdDispatch(rec, gx, 1, 1);
    return 1;
}

static int mock_encode_indirect(N48ComputeHazardTracker *ch, mock_vk_rec *rec, const mock_pso *pso,
                                const mock_buf *ibuf, uint64_t off, int hasEntry, const n48ch_access *acc) {
    if (!n48i_bounds(ibuf->len, off, 2)) return -1;
    const int hasIndirectUsage = (ibuf->usage & MOCK_VK_BUF_USAGE_INDIRECT) != 0;
    if (n48i_dispatch(pso->mode, pso->pcSize, pso->noop, hasEntry, hasIndirectUsage) != N48I_GPU) return 0;
    if (!pso->hasPipeline) return -2;
    if (n48ch_pre_dispatch(ch, acc)) {
        const n48ch_masks m = n48ch_barrier_masks(acc->indirect);
        mock_vkCmdPipelineBarrier(rec, m.srcStage, m.dstStage, m.srcAccess, m.dstAccess);
    }
    mock_n48_DispatchIndirect(rec, ibuf->vkBuf, off);
    return 1;
}

static void mock_end_encoding(N48ComputeHazardTracker *ch, mock_vk_rec *rec) {
    if (!n48ch_flush_needed(ch)) return;
    mock_n48_full_barrier(rec);
    n48ch_reset(ch);
    ch->fullBarriers++;
}

static uint32_t xs32(uint32_t *state) {
    uint32_t x = *state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *state = x;
    return x;
}

int main(int argc, char **argv) {
    {
        const uint32_t local[3]={8,4,2};
        uint32_t pc[12];
        n48i_grid_words(pc,local);
        for(unsigned axis=0;axis<3;axis++)
            if(pc[axis]!=(0x80000000u|local[axis]) || pc[axis+3] || pc[axis+6] || pc[axis+9]!=0x80000000u) return 1;
    }

    N48ComputeHazardTracker t;
    n48ch_access a;

    // ---- 1. Independent dispatches + RAR: 0 compute barriers, 1 trailing endEncoding barrier ----
    n48ch_init(&t);
    CHECK("empty encoder needs no endEncoding flush", !n48ch_flush_needed(&t), "dirty=%d", (int)t.dirty);

    // Dispatch 1: reads 0x100, writes 0x200
    n48ch_acc_begin(&a, false);
    n48ch_acc_add(&a, 0x100, false);
    n48ch_acc_add(&a, 0x200, true);
    CHECK("dispatch 1 (first): 0 barriers", n48ch_pre_dispatch(&t, &a) == 0 && t.dirty && t.nRead == 1 && t.nWritten == 1, "cb=%llu", (unsigned long long)t.computeBarriers);

    // Dispatch 2: reads 0x100 (RAR!), reads 0x300, writes 0x400 (independent!)
    n48ch_acc_begin(&a, false);
    n48ch_acc_add(&a, 0x100, false);
    n48ch_acc_add(&a, 0x300, false);
    n48ch_acc_add(&a, 0x400, true);
    CHECK("dispatch 2 (RAR on 0x100 + disjoint write 0x400): 0 barriers",
          n48ch_pre_dispatch(&t, &a) == 0 && t.computeBarriers == 0 && t.skipped == 1 && t.nRead == 2 && t.nWritten == 2,
          "cb=%llu skipped=%llu nR=%u nW=%u", (unsigned long long)t.computeBarriers, (unsigned long long)t.skipped, t.nRead, t.nWritten);

    // Dispatch 3: completely disjoint (reads 0x500, writes 0x600)
    n48ch_acc_begin(&a, false);
    n48ch_acc_add(&a, 0x500, false);
    n48ch_acc_add(&a, 0x600, true);
    CHECK("dispatch 3 (independent): 0 barriers",
          n48ch_pre_dispatch(&t, &a) == 0 && t.computeBarriers == 0 && t.skipped == 2 && t.nRead == 3 && t.nWritten == 3,
          "cb=%llu skipped=%llu", (unsigned long long)t.computeBarriers, (unsigned long long)t.skipped);
    CHECK("endEncoding needs trailing full barrier after tracked dispatches", n48ch_flush_needed(&t), "dirty=%d", (int)t.dirty);
    n48ch_reset(&t);
    CHECK("after endEncoding / full barrier, tracker is clean", !n48ch_flush_needed(&t) && t.nRead == 0 && t.nWritten == 0, "dirty=%d", (int)t.dirty);

    // ---- 2. RAW (Read-After-Write) hazard ----
    n48ch_init(&t);
    n48ch_acc_begin(&a, false); n48ch_acc_add(&a, 0xA0, true);
    (void)n48ch_pre_dispatch(&t, &a);
    n48ch_acc_begin(&a, false); n48ch_acc_add(&a, 0xA0, false); n48ch_acc_add(&a, 0xB0, true);
    CHECK("RAW: reading earlier written 0xA0 emits compute barrier and resets tables to new dispatch",
          n48ch_pre_dispatch(&t, &a) == 1 && t.computeBarriers == 1 && t.nRead == 1 && t.read[0] == 0xA0 && t.nWritten == 1 && t.written[0] == 0xB0 && t.dirty,
          "cb=%llu nR=%u nW=%u", (unsigned long long)t.computeBarriers, t.nRead, t.nWritten);
    n48ch_masks dm = n48ch_barrier_masks(false);
    CHECK("direct compute barrier masks are COMPUTE -> COMPUTE (SHADER_READ|WRITE)",
          dm.srcStage == N48CH_STAGE_COMPUTE_SHADER && dm.dstStage == N48CH_STAGE_COMPUTE_SHADER &&
          dm.srcAccess == (N48CH_ACCESS_SHADER_WRITE | N48CH_ACCESS_SHADER_READ) &&
          dm.dstAccess == (N48CH_ACCESS_SHADER_READ | N48CH_ACCESS_SHADER_WRITE),
          "src=0x%x/0x%x dst=0x%x/0x%x", dm.srcStage, dm.srcAccess, dm.dstStage, dm.dstAccess);

    // After the RAW barrier cleared 0xA0 from written, reading 0xA0 again is RAR (0 barriers)
    n48ch_acc_begin(&a, false); n48ch_acc_add(&a, 0xA0, false);
    CHECK("post-RAW read of 0xA0 is RAR (no second barrier)", n48ch_pre_dispatch(&t, &a) == 0 && t.computeBarriers == 1, "cb=%llu", (unsigned long long)t.computeBarriers);

    // ---- 3. WAW (Write-After-Write) hazard ----
    n48ch_init(&t);
    n48ch_acc_begin(&a, false); n48ch_acc_add(&a, 0xC0, true);
    (void)n48ch_pre_dispatch(&t, &a);
    n48ch_acc_begin(&a, false); n48ch_acc_add(&a, 0xC0, true);
    CHECK("WAW: writing earlier written 0xC0 emits compute barrier",
          n48ch_pre_dispatch(&t, &a) == 1 && t.computeBarriers == 1 && t.nWritten == 1 && t.written[0] == 0xC0 && t.dirty,
          "cb=%llu", (unsigned long long)t.computeBarriers);

    // ---- 4. WAR (Write-After-Read) hazard ----
    n48ch_init(&t);
    n48ch_acc_begin(&a, false); n48ch_acc_add(&a, 0xD0, false);
    (void)n48ch_pre_dispatch(&t, &a);
    n48ch_acc_begin(&a, false); n48ch_acc_add(&a, 0xD0, true);
    CHECK("WAR: writing earlier read 0xD0 emits compute barrier and clears read table",
          n48ch_pre_dispatch(&t, &a) == 1 && t.computeBarriers == 1 && t.nRead == 0 && t.nWritten == 1 && t.written[0] == 0xD0,
          "cb=%llu nR=%u nW=%u", (unsigned long long)t.computeBarriers, t.nRead, t.nWritten);

    // Same-dispatch read+write upgrades resource to write
    n48ch_init(&t);
    n48ch_acc_begin(&a, false); n48ch_acc_add(&a, 0xE0, false); n48ch_acc_add(&a, 0xE0, true);
    (void)n48ch_pre_dispatch(&t, &a);
    n48ch_acc_begin(&a, false); n48ch_acc_add(&a, 0xE0, false);
    CHECK("same-dispatch read+write records as written -> next read triggers RAW",
          n48ch_pre_dispatch(&t, &a) == 1 && t.computeBarriers == 1, "cb=%llu", (unsigned long long)t.computeBarriers);

    // ---- 5. Indirect dispatch buffer RAW + DRAW_INDIRECT stage/access masks ----
    n48ch_init(&t);
    // Dispatch 1 computes indirect grid into buffer 0x999
    n48ch_acc_begin(&a, false); n48ch_acc_add(&a, 0x999, true);
    (void)n48ch_pre_dispatch(&t, &a);
    // Dispatch 2 is indirect, reading indirect buffer 0x999 and writing 0x888
    n48ch_acc_begin(&a, true);
    n48ch_acc_add(&a, 0x999, false);
    n48ch_acc_add(&a, 0x888, true);
    CHECK("indirect RAW: GPU-written indirect buffer triggers barrier", n48ch_pre_dispatch(&t, &a) == 1, "cb=%llu", (unsigned long long)t.computeBarriers);
    n48ch_masks im = n48ch_barrier_masks(a.indirect);
    CHECK("indirect barrier masks include DRAW_INDIRECT_BIT and INDIRECT_COMMAND_READ_BIT",
          im.srcStage == N48CH_STAGE_COMPUTE_SHADER &&
          im.dstStage == (N48CH_STAGE_COMPUTE_SHADER | N48CH_STAGE_DRAW_INDIRECT) &&
          im.srcAccess == (N48CH_ACCESS_SHADER_WRITE | N48CH_ACCESS_SHADER_READ) &&
          im.dstAccess == (N48CH_ACCESS_SHADER_READ | N48CH_ACCESS_SHADER_WRITE | N48CH_ACCESS_INDIRECT_COMMAND_READ),
          "dstStage=0x%x dstAccess=0x%x", im.dstStage, im.dstAccess);

    // Indirect dispatch with CPU-written indirect buffer (no hazard): 0 barriers
    n48ch_acc_begin(&a, true);
    n48ch_acc_add(&a, 0x777, false);
    n48ch_acc_add(&a, 0x666, true);
    CHECK("indirect without hazard: 0 barriers", n48ch_pre_dispatch(&t, &a) == 0 && t.computeBarriers == 1, "cb=%llu", (unsigned long long)t.computeBarriers);

    // ---- 6. Table overflow (32 written / 32 read) & single-dispatch > 32 saturation ----
    n48ch_init(&t);
    for (uint32_t i = 0; i < N48CH_MAX; i++) {
        n48ch_acc_begin(&a, false); n48ch_acc_add(&a, 0x1000 + i, true);
        if (n48ch_pre_dispatch(&t, &a) != 0) fails++;
    }
    CHECK("32 independent writes fit in written[32] with 0 barriers", t.nWritten == N48CH_MAX && t.computeBarriers == 0, "nW=%u cb=%llu", t.nWritten, (unsigned long long)t.computeBarriers);
    n48ch_acc_begin(&a, false); n48ch_acc_add(&a, 0x1000 + N48CH_MAX, true);
    CHECK("33rd write overflows written[32] -> emits compute barrier and resets nWritten to 1",
          n48ch_pre_dispatch(&t, &a) == 1 && t.computeBarriers == 1 && t.nWritten == 1 && t.dirty, "nW=%u cb=%llu", t.nWritten, (unsigned long long)t.computeBarriers);

    n48ch_init(&t);
    for (uint32_t i = 0; i < N48CH_MAX; i++) {
        n48ch_acc_begin(&a, false); n48ch_acc_add(&a, 0x2000 + i, false);
        if (n48ch_pre_dispatch(&t, &a) != 0) fails++;
    }
    CHECK("32 independent reads fit in read[32] with 0 barriers", t.nRead == N48CH_MAX && t.computeBarriers == 0, "nR=%u cb=%llu", t.nRead, (unsigned long long)t.computeBarriers);
    n48ch_acc_begin(&a, false); n48ch_acc_add(&a, 0x2000 + N48CH_MAX, false);
    CHECK("33rd read overflows read[32] -> emits compute barrier and resets nRead to 1",
          n48ch_pre_dispatch(&t, &a) == 1 && t.computeBarriers == 1 && t.nRead == 1 && t.dirty, "nR=%u cb=%llu", t.nRead, (unsigned long long)t.computeBarriers);

    // Single dispatch reading 35 textures saturates tracker so the NEXT dispatch always barriers
    n48ch_init(&t);
    n48ch_acc_begin(&a, false);
    for (uint32_t i = 0; i < 35; i++) n48ch_acc_add(&a, 0x3000 + i, false);
    CHECK("single 35-read first dispatch sets saturated", n48ch_pre_dispatch(&t, &a) == 0 && t.saturated, "sat=%d", (int)t.saturated);
    n48ch_acc_begin(&a, false); n48ch_acc_add(&a, 0x9000, true);
    CHECK("next dispatch after saturated first dispatch barriers safely", n48ch_pre_dispatch(&t, &a) == 1 && !t.saturated && t.nWritten == 1, "sat=%d nW=%u", (int)t.saturated, t.nWritten);

    // ---- 7. v3 Counterexample (X,Y -> Y -> indirect X,Z), before/after endEncoding stats, and mock Vulkan recorder ----
    {
        // 7a. Prove old 00d8251 FAILS on X,Y -> Y -> indirect X,Z while candidate PASSES
        n48ch_old00d8251 oldT;
        old00d8251_init(&oldT);
        n48ch_acc_begin(&a, false); n48ch_acc_add(&a, 1, true); n48ch_acc_add(&a, 2, true);
        (void)old00d8251_pre_dispatch(&oldT, &a);
        n48ch_acc_begin(&a, false); n48ch_acc_add(&a, 2, false);
        int oldMid = old00d8251_pre_dispatch(&oldT, &a);
        n48ch_acc_begin(&a, true); n48ch_acc_add(&a, 1, false); n48ch_acc_add(&a, 3, true);
        int oldLast = old00d8251_pre_dispatch(&oldT, &a);
        int oldCovers = covers_indirect(oldMid, false) || covers_indirect(oldLast, true);
        CHECK("old 00d8251 counterexample FAILS (X,Y -> Y -> indirect X,Z misses DRAW_INDIRECT sync)",
              oldMid == 1 && oldLast == 0 && oldCovers == 0,
              "direct_barrier=%d indirect_barrier=%d covers_indirect=%d", oldMid, oldLast, oldCovers);

        // 7b. Candidate + mock Vulkan recorder + n48_m59.h:84-86 policy checks + stats BEFORE & AFTER endEncoding
        CHECK("n48_m59.h n48i_dispatch conditions (mode==0, pcSize==0, !placeholder, entry, buffer_usage)",
              n48i_dispatch(0, 0, 0, 1, 1) == N48I_GPU &&
              n48i_dispatch(1, 0, 0, 1, 1) == N48I_REFUSE &&
              n48i_dispatch(0, 48, 0, 1, 1) == N48I_REFUSE &&
              n48i_dispatch(0, 0, 1, 1, 1) == N48I_REFUSE &&
              n48i_dispatch(0, 0, 0, 0, 1) == N48I_REFUSE &&
              n48i_dispatch(0, 0, 0, 1, 0) == N48I_REFUSE &&
              n48i_bounds(64, 0, 2) == 1 && n48i_bounds(64, 2, 2) == 0 && n48i_bounds(12, 4, 2) == 0,
              "all 5 n48i_dispatch gates + n48i_bounds verified");

        mock_vk_rec rec; memset(&rec, 0, sizeof rec);
        N48ComputeHazardTracker ct; n48ch_init(&ct);
        const mock_pso psoWorkgroups = { .mode = 0, .pcSize = 0, .noop = 0, .hasPipeline = 1 };
        // Host initial value of X is {0,0,0} so any accidental CPU snapshot path would skip dispatch instead of calling n48_DispatchIndirect.
        const mock_buf bufX = { .vkBuf = 0xBEEF0001ull, .len = 64, .usage = MOCK_VK_BUF_USAGE_INDIRECT, .cpuWords = { 0, 0, 0, 0 } };
        const uint64_t keyX = bufX.vkBuf, keyY = 0xBEEF0002ull, keyZ = 0xBEEF0003ull;

        // Dispatch 1: writes X and Y
        n48ch_acc_begin(&a, false); n48ch_acc_add(&a, keyX, true); n48ch_acc_add(&a, keyY, true);
        int ok1 = mock_encode_direct(&ct, &rec, &psoWorkgroups, &a, 4);
        // Dispatch 2: direct dispatch reads only Y
        n48ch_acc_begin(&a, false); n48ch_acc_add(&a, keyY, false);
        int ok2 = mock_encode_direct(&ct, &rec, &psoWorkgroups, &a, 4);
        // Dispatch 3: GPU Workgroups indirect dispatch reads X as indirect grid and writes Z
        n48ch_acc_begin(&a, true); n48ch_acc_add(&a, keyX, false); n48ch_acc_add(&a, keyZ, true);
        int ok3 = mock_encode_indirect(&ct, &rec, &psoWorkgroups, &bufX, 0, 1, &a);

        printf("before endEncoding: dispatches=%llu fullBarriers=%llu computeBarriers=%llu\n",
               (unsigned long long)ct.dispatches, (unsigned long long)ct.fullBarriers, (unsigned long long)ct.computeBarriers);
        CHECK("stats after 3rd dispatch BEFORE endEncoding: dispatches==3, fullBarriers==0, computeBarriers==2",
              ok1 == 1 && ok2 == 1 && ok3 == 1 &&
              ct.dispatches == 3 && ct.fullBarriers == 0 && ct.computeBarriers == 2 && n48ch_flush_needed(&ct),
              "dispatches=%llu fullBarriers=%llu computeBarriers=%llu",
              (unsigned long long)ct.dispatches, (unsigned long long)ct.fullBarriers, (unsigned long long)ct.computeBarriers);

        CHECK("mock Vulkan recorder captured n48_DispatchIndirect on X and DRAW_INDIRECT | INDIRECT_COMMAND_READ on 2nd barrier",
              rec.indirectCalls == 1 && rec.n == 5 &&
              rec.cmds[0].kind == 2 &&
              rec.cmds[1].kind == 1 &&
              rec.cmds[1].dstStage == N48CH_STAGE_COMPUTE_SHADER &&
              rec.cmds[2].kind == 2 &&
              rec.cmds[3].kind == 1 &&
              (rec.cmds[3].dstStage & N48CH_STAGE_DRAW_INDIRECT) != 0 &&
              (rec.cmds[3].dstAccess & N48CH_ACCESS_INDIRECT_COMMAND_READ) != 0 &&
              rec.cmds[4].kind == 3 && rec.cmds[4].indirectBuf == keyX && rec.cmds[4].indirectOff == 0,
              "indirectCalls=%u barrier2_dstStage=0x%x barrier2_dstAccess=0x%x",
              rec.indirectCalls, rec.cmds[3].dstStage, rec.cmds[3].dstAccess);

        mock_end_encoding(&ct, &rec);
        printf("after endEncoding:  dispatches=%llu fullBarriers=%llu computeBarriers=%llu\n",
               (unsigned long long)ct.dispatches, (unsigned long long)ct.fullBarriers, (unsigned long long)ct.computeBarriers);
        CHECK("stats AFTER endEncoding flush: dispatches==3, fullBarriers==1, computeBarriers==2 (end flush preserved)",
              ct.dispatches == 3 && ct.fullBarriers == 1 && ct.computeBarriers == 2 && !n48ch_flush_needed(&ct) &&
              rec.n == 6 && rec.cmds[5].kind == 1 && rec.cmds[5].dstStage == MOCK_VK_STAGE_ALL_COMMANDS,
              "dispatches=%llu fullBarriers=%llu computeBarriers=%llu",
              (unsigned long long)ct.dispatches, (unsigned long long)ct.fullBarriers, (unsigned long long)ct.computeBarriers);
    }

    // ---- 8. 33 unique writes saturate indirectWritten -> next indirect dispatch barriers and resets indirectSaturated ----
    {
        n48ch_init(&t);
        for (uint32_t i = 0; i < N48CH_MAX + 1u; i++) {
            n48ch_acc_begin(&a, false);
            n48ch_acc_add(&a, 0x5000ull + i, true);
            (void)n48ch_pre_dispatch(&t, &a);
        }
        const bool satBefore = t.indirectSaturated;
        n48ch_acc_begin(&a, true);
        n48ch_acc_add(&a, 0x9999ull, false); // even an unrelated indirect buffer barriers when indirectSaturated is set
        const int indB = n48ch_pre_dispatch(&t, &a);
        const bool satAfter = t.indirectSaturated;
        printf("33 writes saturated=%d next indirect barrier=%d after_saturated=%d\n", (int)satBefore, indB, (int)satAfter);
        CHECK("33 writes set indirectSaturated=1; next indirect dispatch emits barrier and clears indirectSaturated=0",
              satBefore && indB == 1 && !satAfter && t.nIndirectWritten == 0,
              "saturated=%d barrier=%d after_saturated=%d", (int)satBefore, indB, (int)satAfter);
    }

    // ---- 9. 100,000 random seed-37 dispatches (128 handles): 0 missed vs ground-truth oracle (and old 00d8251 misses > 0) ----
    {
        uint32_t rng = 37u;
        N48ComputeHazardTracker cand; n48ch_init(&cand);
        n48ch_old00d8251 oldT; old00d8251_init(&oldT);
        uint8_t candCompW[129] = {0}, candCompR[129] = {0}, candIndW[129] = {0};
        uint8_t oldIndW[129] = {0};
        uint64_t earlierInd = 0, candMissedInd = 0, candMissedComp = 0, oldMissedInd = 0;

        for (uint32_t step = 0; step < 100000u; step++) {
            uint32_t r = xs32(&rng);
            if ((r & 63u) == 0u) {
                n48ch_reset(&cand);
                old00d8251_reset(&oldT);
                memset(candCompW, 0, sizeof candCompW);
                memset(candCompR, 0, sizeof candCompR);
                memset(candIndW, 0, sizeof candIndW);
                memset(oldIndW, 0, sizeof oldIndW);
                continue;
            }
            const bool indirect = (r % 5u) == 0u;
            n48ch_acc_begin(&a, indirect);
            uint32_t gridH = 0;
            if (indirect) {
                gridH = (xs32(&rng) % 128u) + 1u;
                n48ch_acc_add(&a, gridH, false);
            }
            const uint32_t na = (xs32(&rng) % 4u) + 1u;
            for (uint32_t k = 0; k < na; k++) {
                const uint32_t h = (xs32(&rng) % 128u) + 1u;
                const bool w = (xs32(&rng) & 1u) != 0u;
                n48ch_acc_add(&a, h, w);
            }

            const bool needIndCand = indirect && candIndW[gridH];
            if (needIndCand) earlierInd++;
            bool needCompCand = false;
            for (uint32_t i = 0; i < a.n; i++) {
                const uint32_t h = (uint32_t)a.h[i];
                if (candCompW[h] || (a.w[i] && candCompR[h])) { needCompCand = true; break; }
            }
            const int cb = n48ch_pre_dispatch(&cand, &a);
            if (needIndCand && !covers_indirect(cb, indirect)) candMissedInd++;
            if (needCompCand && !cb) candMissedComp++;
            if (cb) {
                memset(candCompW, 0, sizeof candCompW);
                memset(candCompR, 0, sizeof candCompR);
                if (indirect) memset(candIndW, 0, sizeof candIndW);
            }
            for (uint32_t i = 0; i < a.n; i++) {
                const uint32_t h = (uint32_t)a.h[i];
                if (a.w[i]) { candCompW[h] = 1; candIndW[h] = 1; }
                else candCompR[h] = 1;
            }

            const bool needIndOld = indirect && oldIndW[gridH];
            const int ob = old00d8251_pre_dispatch(&oldT, &a);
            if (needIndOld && !covers_indirect(ob, indirect)) oldMissedInd++;
            if (ob && indirect) memset(oldIndW, 0, sizeof oldIndW);
            for (uint32_t i = 0; i < a.n; i++) if (a.w[i]) oldIndW[(uint32_t)a.h[i]] = 1;
        }
        printf("100000 seed-37 dispatches: earlier write to indirect grid=%llu candidate_missed=%llu (compute_missed=%llu) old00d8251_missed=%llu\n",
               (unsigned long long)earlierInd, (unsigned long long)candMissedInd, (unsigned long long)candMissedComp, (unsigned long long)oldMissedInd);
        CHECK("100,000 seed-37 random dispatches: 0 missed indirect/compute hazards (while old 00d8251 misses > 0)",
              earlierInd > 1500 && candMissedInd == 0 && candMissedComp == 0 && oldMissedInd > 0,
              "earlierInd=%llu candMissed=%llu oldMissed=%llu",
              (unsigned long long)earlierInd, (unsigned long long)candMissedInd, (unsigned long long)oldMissedInd);
    }

    // ---- 10. Benchmark barrier preservation: Metal A (15 compute barriers) & Metal B (999 compute barriers) ----
    {
        n48ch_init(&t);
        for (uint32_t d = 0; d < 256u; d++) {
            const uint32_t p = d % 16u;
            n48ch_acc_begin(&a, false);
            n48ch_acc_add(&a, 0xA000ull + p, false);
            n48ch_acc_add(&a, 0xB000ull + p, true);
            (void)n48ch_pre_dispatch(&t, &a);
        }
        CHECK("Metal A (256 dispatches across 16 pairs): preserves exact 15 computeBarriers",
              t.dispatches == 256 && t.computeBarriers == 15 && t.fullBarriers == 0,
              "dispatches=%llu computeBarriers=%llu", (unsigned long long)t.dispatches, (unsigned long long)t.computeBarriers);

        n48ch_init(&t);
        for (uint32_t d = 0; d < 4000u; d++) {
            const uint32_t s = d % 4u;
            n48ch_acc_begin(&a, false);
            n48ch_acc_add(&a, 0xA000ull + s, false);
            n48ch_acc_add(&a, 0xB000ull + s, true);
            (void)n48ch_pre_dispatch(&t, &a);
        }
        CHECK("Metal B (4000 dispatches across 4 sets): preserves exact 999 computeBarriers",
              t.dispatches == 4000 && t.computeBarriers == 999 && t.fullBarriers == 0,
              "dispatches=%llu computeBarriers=%llu", (unsigned long long)t.dispatches, (unsigned long long)t.computeBarriers);
    }

    // ---- 11. Source wiring check (Navi48ComputeBlit.m) ----
    {
        char *src = n48_bundle_source(argc > 1 ? argv[1] : ".");
        CHECK("source pin: root-owned /private/tmp/n48m-fullcbarrier switch + n48CHFlush in endEncoding + n48ComputeHazardStats",
              src && strstr(src, "n48_switch_open_root(\"/private/tmp/n48m-fullcbarrier\")") &&
              strstr(src, "n48CHPre:") && strstr(src, "n48CHPost:") && strstr(src, "[self n48CHFlush]") &&
              strstr(src, "- (NSDictionary *)n48ComputeHazardStats") &&
              strstr(src, "n48i_dispatch([_pso mode],[_pso pcSize],[_pso noop],n48_DispatchIndirect!=NULL,1)") &&
              strstr(src, "VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT"),
              "wired");
        free(src);
    }

    printf("%s (%d failure%s)\n", fails ? "FAILED" : "ALL PASSED", fails, fails == 1 ? "" : "s");
    return fails != 0;
}
