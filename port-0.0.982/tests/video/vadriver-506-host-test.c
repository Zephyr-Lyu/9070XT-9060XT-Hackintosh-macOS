// Host tests for Navi48VADriver 0.5.6: (1) the banded NV12 copy gives exactly the bytes of a row-by-row memcpy for several layouts,
// and its time for a 4K picture; (2) the guarded read with the 2 ms region memory: readable, unreadable, gone-after-being-seen.
#include "bridge.h"
#include "record.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <mach/mach_time.h>
#include <unistd.h>
static double ms(uint64_t t) { static mach_timebase_info_data_t tb; if (!tb.denom) mach_timebase_info(&tb); return (double)t * tb.numer / tb.denom / 1e6; }
static int one(uint32_t w, uint32_t h, size_t sp, size_t dp, double *best) {
    const size_t sbytes = sp * h + sp * (h / 2) + 4096, dbytes = dp * h + dp * (h / 2) + 4096;
    uint8_t *s = NULL, *d = NULL, *ref = NULL; posix_memalign((void **)&s, 4096, sbytes); posix_memalign((void **)&d, 4096, dbytes); ref = malloc(dbytes);
    for (size_t i = 0; i < sbytes; i++) s[i] = (uint8_t)(i * 2654435761u >> 13);
    memset(d, 0xEE, dbytes); memset(ref, 0xEE, dbytes);
    struct n48_nv12_view sv = { s, sbytes, 0, sp * h, sp, sp, w, h }, dv = { d, dbytes, 0, dp * h, dp, dp, w, h };
    for (uint32_t y = 0; y < h; y++) memcpy(ref + y * dp, s + y * sp, w);
    for (uint32_t y = 0; y < h / 2; y++) memcpy(ref + dp * h + y * dp, s + sp * h + y * sp, w);
    double b = 1e9; int ok = 1;
    for (int r = 0; r < 12; r++) { uint64_t t0 = mach_absolute_time(); ok &= n48_nv12_copy(&dv, &sv); double t = ms(mach_absolute_time() - t0); if (t < b) b = t; }
    const int same = !memcmp(d, ref, dbytes);
    if (best) *best = b;
    free(s); free(d); free(ref);
    return ok && same;
}
int main(void) {
    int fails = 0; double t4k = 0;
    struct { uint32_t w, h; size_t sp, dp; } c[] = { {3840, 2160, 3840, 3840}, {3840, 2160, 4096, 3840}, {4096, 2304, 4096, 4096}, {1920, 1080, 2048, 1920}, {7680, 2160, 7680, 7680}, {3842, 2162, 4096, 3904}, {640, 480, 768, 640} };
    for (unsigned i = 0; i < sizeof c / sizeof c[0]; i++) { double b; const int ok = one(c[i].w, c[i].h, c[i].sp, c[i].dp, &b); if (i == 0) t4k = b; if (!ok) { fails++; printf("FAIL copy %ux%u pitch %zu -> %zu\n", c[i].w, c[i].h, c[i].sp, c[i].dp); } }
    printf("copy: %d layouts, %d wrong; 3840x2160 best of 12: %.3f ms (%s)\n", (int)(sizeof c / sizeof c[0]), fails, t4k, access("/private/tmp/n48va-copy1", F_OK) == 0 ? "single thread" : "bands");
    // guarded reads
    uint8_t buf[512]; uint8_t *page = mmap(NULL, 16384, PROT_READ | PROT_WRITE, MAP_ANON | MAP_PRIVATE, -1, 0); memset(page, 0x5A, 16384);
    int r1 = n48_vm_read((uintptr_t)page + 100, buf, 512) && buf[0] == 0x5A && buf[511] == 0x5A;
    int r2 = n48_vm_read((uintptr_t)page + 8000, buf, 300) && buf[299] == 0x5A;          // served from the region memory
    mprotect(page, 16384, PROT_NONE);
    int r3 = !n48_vm_read((uintptr_t)page + 100, buf, 512) && buf[0] == 0;                // seen 0 ms ago, unreadable now: must fail cleanly
    munmap(page, 16384);
    int r4 = !n48_vm_read((uintptr_t)page + 100, buf, 512);                                // gone: must fail, not crash
    usleep(3000);
    int r5 = !n48_vm_read((uintptr_t)page + 100, buf, 512) && !n48_vm_read(0, buf, 8) && !n48_vm_read((uintptr_t)buf, buf, 4096);
    uint64_t t0 = mach_absolute_time(); uint8_t *q = malloc(8192); memset(q, 1, 8192); int okr = 1;
    for (int i = 0; i < 20000; i++) okr &= n48_vm_read((uintptr_t)q + (i % 15) * 512, buf, 512);
    printf("reads: readable %d, cached %d, unreadable-after-seen %d, unmapped %d, late/zero/oversize %d, 20000 reads ok %d in %.1f ms\n", r1, r2, r3, r4, r5, okr, ms(mach_absolute_time() - t0));
    if (!(r1 && r2 && r3 && r4 && r5 && okr)) fails++;
    printf("%s\n", fails ? "FAIL" : "PASS");
    return fails != 0;
}
