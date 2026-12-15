// test-computehazard.c: host unit test of n48_computehazard.h (write-hazard-tracked compute barriers).
#include <stdio.h>
#include <string.h>
#include "n48_computehazard.h"
#include "n48_test_source.h"

static int fails;
#define CHECK(name, cond, ...) do { int ok_ = (cond); printf("%s %s: ", ok_ ? "ok  " : "FAIL", name); printf(__VA_ARGS__); printf("\n"); if (!ok_) fails++; } while (0)

int main(int argc, char **argv) {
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

    // ---- 7. Source wiring check (Navi48ComputeBlit.m) ----
    {
        char *src = n48_bundle_source(argc > 1 ? argv[1] : ".");
        CHECK("source pin: root-owned /private/tmp/n48m-fullcbarrier switch + n48CHFlush in endEncoding",
              src && strstr(src, "n48_switch_open_root(\"/private/tmp/n48m-fullcbarrier\")") &&
              strstr(src, "n48CHPre:") && strstr(src, "n48CHPost:") && strstr(src, "[self n48CHFlush]"),
              "wired");
        free(src);
    }

    printf("%s (%d failure%s)\n", fails ? "FAILED" : "ALL PASSED", fails, fails == 1 ? "" : "s");
    return fails != 0;
}
