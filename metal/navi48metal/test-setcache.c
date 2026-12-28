// Host test of n48_setcache.h against a plain model: a find returns a set only when a set with exactly that key was kept in one of the two
// living generations, a retired generation's pools are given back once, and refused pools are offered again.
#include "n48_setcache.h"
#include "n48_test_source.h"
#include <stdio.h>
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); return 1; } } while (0)
static uint64_t R = 88172645463325252ull; static uint32_t rnd(uint32_t n) { R ^= R << 13; R ^= R >> 7; R ^= R << 17; return (uint32_t)((R >> 11) % n); }
static uint32_t given, refuse; static uint64_t seen[4096];
static int give(uint64_t p, void *ctx) { (void)ctx; if (refuse && rnd(refuse) == 0) return 0; seen[given++ & 4095] = p; return 1; }
typedef struct { uint64_t set, gen; } model;
static void key(n48sc_key *k, uint32_t id) { n48sc_begin(k, 1 + id % 7); const uint32_t n = 1 + id % 23; for (uint32_t i = 0; i < n; i++) n48sc_push(k, i == n - 1 ? id : i * 3 + id % 5); n48sc_end(k); }
int main(int argc, char **argv) {
    static n48sc c; n48sc_key k; int old; CHECK(n48sc_init(&c));
    n48sc_begin(&k, 0); n48sc_end(&k); CHECK(k.over); CHECK(!n48sc_find(&c, &k, &old));
    n48sc_begin(&k, 5); for (uint32_t i = 0; i < N48SC_KEYW; i++) n48sc_push(&k, i); n48sc_end(&k); CHECK(k.over && k.n == N48SC_KEYW); CHECK(!n48sc_keep(&c, &k, c.id, 9));
    CHECK(n48sc_app("X-Plane")); CHECK(!n48sc_app(NULL) && !n48sc_app("") && !n48sc_app("X-Plan") && !n48sc_app("X-Plane 12") && !n48sc_app("WindowServer"));
    // the moving rule
    CHECK(n48sc_moves(0, 65536, 4, UINT32_MAX)); CHECK(!n48sc_moves(4, 65536, 4, UINT32_MAX)); CHECK(n48sc_moves(256, 65792, 4, UINT32_MAX)); CHECK(!n48sc_moves(2, 1 << 20, 4, UINT32_MAX));
    CHECK(!n48sc_moves(1 << 20, 1 << 10, 4, UINT32_MAX)); CHECK(!n48sc_moves(0, 1ull << 33, 4, UINT32_MAX)); CHECK(!n48sc_moves(1ull << 32, 1ull << 34, 4, UINT64_MAX)); CHECK(n48sc_moves(3, 1 << 20, 0, UINT32_MAX));
    static model m[200000]; uint64_t set = 0x1000, gen = c.id, hits = 0, olds = 0, refused = 0, wrong = 0, pools = 0, lost = 0; uint32_t base = 0;
    for (uint32_t step = 0; step < 3000000; step++) {
        if (step % 60 == 0) base = (base + 1) % 150000;   // the scene moves on
        const uint32_t id = (base + (rnd(4) ? rnd(2000) : rnd(12000))) % 200000; key(&k, id);
        const uint64_t s = n48sc_find(&c, &k, &old);
        const int alive = m[id].set && m[id].gen + 1 >= c.id;
        if (s) { hits++; olds += (uint64_t)old; if (!alive || m[id].set != s || (old ? m[id].gen == c.id : m[id].gen != c.id)) wrong++; continue; }
        if (alive) { if (old) refused++; else lost++; }
        if (n48sc_full(&c)) { refuse = step & 1 ? 9 : 0; n48sc_turn(&c, give, NULL); CHECK(c.id == ++gen); }
        if (!c.g[c.cur].open || rnd(200) == 0) CHECK(n48sc_addpool(&c, ++pools));
        set += 16; const uint64_t g = c.id; CHECK(n48sc_keep(&c, &k, g, set)); m[id] = (model){ set, g };
        if (rnd(1000) == 0) CHECK(!n48sc_keep(&c, &k, g - 1, set + 1));   // a set of an older generation is not kept
    }
    CHECK(!wrong && !lost); CHECK(gen > 4 && olds && refused);
    refuse = 0; n48sc_turn(&c, give, NULL); n48sc_turn(&c, give, NULL); CHECK(given == pools); CHECK(!c.g[0].npools && !c.g[1].npools);
    for (uint32_t i = 0; i < given && i < 4096 && given <= 4096; i++) for (uint32_t j = i + 1; j < given; j++) CHECK(seen[i] != seen[j]);
    // how the bundle uses it: the fence serial is opened before a set is looked up, and a timed-out command buffer stops the cache before its serial is closed
    char *src = n48_bundle_source(argc > 1 ? argv[1] : "."); CHECK(src); const char *ser = strstr(src, "[_cb n48Ser243];   // The fence serial first"), *find = strstr(src, "s = n48ks_find(&key);");
    CHECK(ser && find && ser < find); CHECK(strstr(src, "atomic_store(&N48KS.dead, 1); n48p_timeout_close(&N48P.p, s);")); free(src);
    printf("test-setcache: PASS (%llu finds, %llu in the previous generation, %llu built again, %llu generations, %llu pools)\n", (unsigned long long)hits, (unsigned long long)olds, (unsigned long long)refused, (unsigned long long)gen, (unsigned long long)pools);
    return 0;
}
