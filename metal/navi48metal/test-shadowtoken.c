// Host test of n48_shadowtoken.h: the token round-trips through a real IOSurface, every 64-bit value survives, a value of
// another type reads as "no token", and storing it does not change the surface's seed.
#include "n48_shadowtoken.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char *slurp(const char *dir, const char *rel) {
    char p[1024]; snprintf(p, sizeof p, "%s/%s", dir, rel);
    FILE *f = fopen(p, "rb"); if (!f) return NULL;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    char *b = malloc((size_t)n + 1); if (b) { b[fread(b, 1, (size_t)n, f)] = 0; } fclose(f); return b;
}

static int fails;
#define T(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

int main(int argc, char **argv) {
    const char *dir = argc > 1 ? argv[1] : ".";
    {   // the token rides in the upper halves of two 32-bit words; the same numbers as the kernel's test (tests/shadow_token_test.cpp)
        uint64_t b = 15360ull, p = 0x42475241ull; n48sh_pack_token(0x1122334455667788ull, &b, &p);
        T(b == 0x5566778800003C00ull && p == 0x1122334442475241ull);
        b = 0xAAAAAAAA00003C00ull; p = 0xBBBBBBBB42475241ull; n48sh_pack_token(0, &b, &p); T(b == 15360ull && p == 0x42475241ull);
        T(N48SH_BIND_WORDS == 7u && N48SH_FLAG_TOKEN == 4ull);
    }
    {   // THE SHIPPED RADV LIBRARY DECIDES THE SHAPE of the calls: exactly 7 words in for selector 48, 3 for 49, 4 out. The bundle
        // must call with those counts (a call with 8 words never reached the kernel: -EINVAL, and no shadow was made).
        char *rv = slurp(dir, "../../mesa/new-files/src/amd/common/darwin/ac_darwin_kext.c"), *im = slurp(dir, "Navi48CoreImport.m");
        T(rv && im);
        if (rv && im) {
            T(strstr(rv, "nsin != (sel == 48u ? 7u : 3u) || !sout || !nsout || *nsout != 4u") != NULL);
            T(strstr(im, "n48sh_kcall(48u, in, N48SH_BIND_WORDS, o)") != NULL);
            int calls48 = 0, calls49 = 0, calls49ok = 0;
            for (const char *q = im; (q = strstr(q, "n48sh_kcall(48u")) != NULL; q++) calls48++;
            for (const char *q = im; (q = strstr(q, "n48sh_kcall(49u, ")) != NULL; q++) { calls49++; const char *c = strchr(q + 17, ','); if (c && !strncmp(c, ", 3, ", 5)) calls49ok++; }
            T(calls48 == 1); T(calls49 >= 5 && calls49ok == calls49);       // every selector-49 call passes exactly three words
            T(strstr(im, "uint32_t nout = 4;") != NULL);                     // and asks for exactly four words back
        }
        free(rv); free(im);
    }
    int w = 64, h = 64, bpe = 4;
    CFMutableDictionaryRef d = CFDictionaryCreateMutable(NULL, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    CFNumberRef nw = CFNumberCreate(NULL, kCFNumberIntType, &w), nh = CFNumberCreate(NULL, kCFNumberIntType, &h), nb = CFNumberCreate(NULL, kCFNumberIntType, &bpe);
    CFDictionarySetValue(d, kIOSurfaceWidth, nw); CFDictionarySetValue(d, kIOSurfaceHeight, nh); CFDictionarySetValue(d, kIOSurfaceBytesPerElement, nb);
    IOSurfaceRef s = IOSurfaceCreate(d);
    T(n48sh_surface_token(NULL) == 0);
    if (!s) { printf("# skip: this machine cannot create an IOSurface, the round trip did not run\n"); return fails ? 1 : 0; }

    T(n48sh_surface_token(s) == 0);                                   // a new surface carries none
    const uint32_t seed0 = IOSurfaceGetSeed(s);
    const uint64_t vals[] = { 1ull, 0x1122334455667788ull, 0x8000000000000000ull, 0xFFFFFFFFFFFFFFFFull, 0x00000000FFFFFFFFull };
    for (unsigned i = 0; i < sizeof vals / sizeof vals[0]; i++) { n48sh_publish_token(s, vals[i]); T(n48sh_surface_token(s) == vals[i]); }
    T(IOSurfaceGetSeed(s) == seed0);                                  // the pages did not "change"
    n48sh_publish_token(s, 0); T(n48sh_surface_token(s) == vals[4]);  // 0 is never stored: the last token stays
    n48sh_publish_token(NULL, 5);

    IOSurfaceSetValue(s, N48SH_TOKEN_KEY, CFSTR("not a number")); T(n48sh_surface_token(s) == 0);
    double f = 3.5; CFNumberRef fn = CFNumberCreate(NULL, kCFNumberDoubleType, &f);
    IOSurfaceSetValue(s, N48SH_TOKEN_KEY, fn); T(n48sh_surface_token(s) == 0);
    IOSurfaceSetValue(s, N48SH_TOKEN_KEY, kCFBooleanTrue); T(n48sh_surface_token(s) == 0);
    IOSurfaceRemoveValue(s, N48SH_TOKEN_KEY); T(n48sh_surface_token(s) == 0);

    // the same surface through a second reference of this process (what another holder sees: the value lives in the kernel object)
    n48sh_publish_token(s, 0xABCDEF0123456789ull);
    IOSurfaceRef again = IOSurfaceLookup(IOSurfaceGetID(s));
    T(again != NULL); if (again) { T(n48sh_surface_token(again) == 0xABCDEF0123456789ull); CFRelease(again); }

    CFRelease(fn); CFRelease(s); CFRelease(d); CFRelease(nw); CFRelease(nh); CFRelease(nb);
    if (fails) { printf("test-shadowtoken: %d FAILED\n", fails); return 1; }
    printf("test-shadowtoken: ok\n"); return 0;
}
