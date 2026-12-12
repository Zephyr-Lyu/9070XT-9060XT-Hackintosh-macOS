// test-fbcache.c: host unit test of n48_fbcache.h (lifetime-safe, fence-gated 64-entry VkFramebuffer LRU cache).
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fail_realloc;
static void *test_realloc(void *p, size_t sz) {
    if (fail_realloc) return NULL;
    return realloc(p, sz);
}
#define N48FB_REALLOC test_realloc
#include "n48_fbcache.h"

static int fails;
#define CHECK(name, cond, ...) do { int ok_ = (cond); printf("%s %s: ", ok_ ? "ok  " : "FAIL", name); printf(__VA_ARGS__); printf("\n"); if (!ok_) fails++; } while (0)

static n48fb_key mk(uint64_t rp, uint32_t w, uint32_t h, uint64_t view, uint64_t uid) {
    n48fb_key k; memset(&k, 0, sizeof k);
    k.rp = rp; k.w = w; k.h = h; k.layers = 1; k.natt = 1;
    k.views[0] = view; k.uids[0] = uid;
    return k;
}

static char *fb_slurp(const char *path) {
    FILE *f = fopen(path, "rb"); if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return NULL; }
    const long n = ftell(f); if (n < 0) { fclose(f); return NULL; }
    rewind(f);
    char *b = malloc((size_t)n + 1); if (!b) { fclose(f); return NULL; }
    const size_t got = fread(b, 1, (size_t)n, f); fclose(f); b[got] = 0; return b;
}

int main(void) {
    n48fb_cache c;
    n48fb_init(&c, 1);
    uint64_t ex = 0, out[32];

    // 1. Hit, miss, and key field sensitivity
    n48fb_key k1 = mk(0x10, 3840, 2160, 0x100, 1);
    CHECK("empty miss", n48fb_find(&c, &k1) == 0 && c.misses == 1, "misses=%llu", (unsigned long long)c.misses);
    CHECK("put adopts fb", n48fb_put(&c, &k1, 0xFB01, 5, &ex) == 1 && ex == 0 && c.n == 1, "n=%u", c.n);
    CHECK("exact key hits", n48fb_find(&c, &k1) == 0xFB01 && c.hits == 1, "hits=%llu", (unsigned long long)c.hits);
    CHECK("duplicate put returns existing", n48fb_put(&c, &k1, 0xFB99, 6, &ex) == 0 && ex == 0xFB01 && c.n == 1, "ex=%#llx", (unsigned long long)ex);
    n48fb_key kdiff = k1; kdiff.w = 1920; CHECK("width differs -> miss", n48fb_find(&c, &kdiff) == 0, "miss");
    kdiff = k1; kdiff.layers = 2;         CHECK("layers differs -> miss", n48fb_find(&c, &kdiff) == 0, "miss");
    kdiff = k1; kdiff.views[0] = 0x101;   CHECK("view differs -> miss", n48fb_find(&c, &kdiff) == 0, "miss");
    kdiff = k1; kdiff.uids[0] = 2;        CHECK("texUid differs -> miss (prevents handle-reuse aliasing)", n48fb_find(&c, &kdiff) == 0, "miss");

    // 2. LRU eviction + fence-gated retirement
    n48fb_destroy(&c); n48fb_init(&c, 1);
    for (uint32_t i = 0; i < N48FB_CAP; i++) {
        n48fb_key ki = mk(0x20, 100 + i, 100, 0x1000 + i, 100 + i);
        n48fb_put(&c, &ki, 0xA000 + i, 10, &ex);
    }
    // Touch entry 0 so entry 1 is LRU
    n48fb_key k0 = mk(0x20, 100, 100, 0x1000, 100);
    CHECK("touch entry 0", n48fb_find(&c, &k0) == 0xA000, "hit");
    n48fb_key kover = mk(0x20, 999, 100, 0x9999, 999);
    CHECK("insert 65th evicts LRU (entry 1) to retire queue at stamp 42", n48fb_put(&c, &kover, 0xBEEF, 42, &ex) == 1 && c.evicts == 1 && c.nrt == 1, "nrt=%zu", c.nrt);
    CHECK("entry 0 survived, entry 1 evicted", n48fb_find(&c, &k0) == 0xA000 && n48fb_find(&c, &(n48fb_key){ .rp=0x20, .w=101, .h=100, .layers=1, .natt=1, .views={0x1001}, .uids={101} }) == 0, "ok");
    CHECK("retired fb NOT popped before fence clears", n48fb_pop_retired(&c, 41, out, 32) == 0 && c.nrt == 1, "nrt=%zu", c.nrt);
    CHECK("retired fb popped once completed >= stamp", n48fb_pop_retired(&c, 42, out, 32) == 1 && out[0] == 0xA001 && c.nrt == 0, "out=%#llx", (unsigned long long)out[0]);

    // 3. Eager texture eviction clears BOTH live and retired entries referencing uid
    n48fb_destroy(&c); n48fb_init(&c, 1);
    n48fb_key ka = mk(0x30, 800, 600, 0x200, 77);
    n48fb_key kb = mk(0x31, 800, 600, 0x200, 77); kb.natt = 2; kb.views[1] = 0x201; kb.uids[1] = 88;
    n48fb_put(&c, &ka, 0xC001, 10, &ex);
    n48fb_put(&c, &kb, 0xC002, 10, &ex);
    // Also force one entry referencing uid 77 into retire queue (not yet fence-cleared)
    CHECK("retire_push succeeds", n48fb_retire_push(&c, 0xC003, 999, ka.uids, ka.natt) == 1, "nrt=%zu", c.nrt);
    uint32_t ne = n48fb_evict_tex(&c, 77, out, 32);
    CHECK("tex eviction removes all 3 entries (2 live + 1 retired) referencing uid 77", ne == 3 && c.n == 0 && c.nrt == 0, "ne=%u n=%u nrt=%zu", ne, c.n, c.nrt);
    CHECK("evicted keys miss afterwards", n48fb_find(&c, &ka) == 0 && n48fb_find(&c, &kb) == 0, "miss");
    n48fb_destroy(&c);

    // 4. OOM on retire-list realloc during LRU eviction preserves LRU slot and leaks nothing
    n48fb_init(&c, 1);
    for (uint32_t i = 0; i < N48FB_CAP; i++) {
        n48fb_key ki = mk(0x40, 200 + i, 200, 0x2000 + i, 200 + i);
        n48fb_put(&c, &ki, 0xD000 + i, 10, &ex);
    }
    fail_realloc = 1;
    n48fb_key koom = mk(0x40, 999, 200, 0x9999, 999);
    ex = 0x1234;
    CHECK("oom: put declines adoption with existing == 0 when retire realloc fails",
          n48fb_put(&c, &koom, 0xDEAD, 50, &ex) == 0 && ex == 0 && c.evicts == 0 && c.nrt == 0 && c.n == N48FB_CAP,
          "ex=%#llx evicts=%llu nrt=%zu n=%u", (unsigned long long)ex, (unsigned long long)c.evicts, c.nrt, c.n);
    fail_realloc = 0;
    n48fb_key klru = mk(0x40, 200, 200, 0x2000, 200);
    CHECK("oom: LRU entry 0 stayed intact in cache (no handle leaked)", n48fb_find(&c, &klru) == 0xD000, "hit");
    CHECK("oom: rejected key was not inserted", n48fb_find(&c, &koom) == 0, "miss");
    // Once memory is available again, eviction succeeds cleanly (now entry 1 is LRU since entry 0 was touched above)
    CHECK("oom recovery: subsequent put evicts LRU entry 1 cleanly",
          n48fb_put(&c, &koom, 0xBEEF, 55, &ex) == 1 && ex == 0 && c.evicts == 1 && c.nrt == 1,
          "evicts=%llu nrt=%zu", (unsigned long long)c.evicts, c.nrt);
    CHECK("oom recovery: retired entry 1 popped once fence clears",
          n48fb_pop_retired(&c, 55, out, 32) == 1 && out[0] == 0xD001 && c.nrt == 0,
          "out=%#llx", (unsigned long long)out[0]);
    n48fb_destroy(&c);

    // 5. OFF switch
    n48fb_init(&c, 0);
    CHECK("off: find/put/evict are no-ops", n48fb_find(&c, &k1) == 0 && n48fb_put(&c, &k1, 0x1, 0, &ex) == 0 && n48fb_evict_tex(&c, 1, out, 32) == 0, "off");
    n48fb_destroy(&c);

    // 6. Wiring: a Metal 4 layered pass replaces the encoder's views with ones it frees with the command buffer. Those must never be
    //    cached under the textures' uids (the cache would keep a framebuffer whose views are gone for as long as the textures live).
    {
        char *enc = fb_slurp("Navi48RenderEncoder.m"), *m105 = fb_slurp("n48_m4map105_encoder.inc"), *hdr = fb_slurp("Navi48InternalCommands.h");
        CHECK("wiring: the sources are readable", enc && m105 && hdr, "run from metal/navi48metal");
        if (enc && m105 && hdr) {
            CHECK("wiring: the encoder has the no-cache flag", strstr(hdr, "BOOL _fbNoCache;") != NULL, "Navi48InternalCommands.h");
            CHECK("wiring: the M105 layered views set it", strstr(m105, "memcpy(_views,owner->views,_na*sizeof(VkImageView));_fbNoCache=YES;") != NULL, "n48_m4map105_encoder.inc");
            CHECK("wiring: the fetch framebuffer is not cached for those views",
                  strstr(enc, "fbUids[i] = (_tex[i] && !_fbNoCache) ? [_tex[i] uniqueIdentifier] : 0;") != NULL, "Navi48RenderEncoder.m");
            int views = 0; for (const char *q = m105; (q = strstr(q, "memcpy(_views")) != NULL; q++) views++;
            CHECK("wiring: no other copy of foreign views in the M105 encoder", views == 1, "%d", views);
        }
        free(enc); free(m105); free(hdr);
    }

    printf("%s (%d failure%s)\n", fails ? "FAILED" : "ALL PASSED", fails, fails == 1 ? "" : "s");
    return fails != 0;
}
