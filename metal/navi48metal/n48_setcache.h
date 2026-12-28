// n48_setcache.h: descriptor sets kept across command buffers, as plain C (no Vulkan, no Foundation; host test: test-setcache.c).
//
// A set may be used again when it would be written with the same contents. The key holds, for one stage of one pipeline, a number for the
// stage's set layout and then for every slot the number of the object in it. The numbers come from one counter and are never given out
// twice, so an object made at the address (or with the Vulkan handle) of a freed one can not match an entry of the freed one: an entry whose
// objects are gone is simply never found again.
//
// A moving buffer slot (a dynamic descriptor) is written as the whole buffer from its start; the offset is given at the bind and is not in
// the key. n48sc_moves says when: the offset is aligned and N48SC_TAIL bytes follow it, so that every read of a constant block stays inside
// the buffer exactly as before. Every other offset is written into the set, is in the key, and the bind supplies zero.
//
// Lifetime: two generations of sets, each with its own descriptor pools. New sets go into the current one. When it is full the previous
// one is retired as a whole: its pools go to the fence-gated free list (n48_dp_give), which hands a pool out again only when every command
// buffer that was open at that moment has completed. A command buffer opens its fence serial BEFORE it looks a set up, so a set it found
// can not be reset under it. Sets of the previous generation that are still in use are rebuilt in the current one, one in eight finds.
#ifndef N48_SETCACHE_H
#define N48_SETCACHE_H
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define N48SC_KEYW  96u          // longest key (words); a longer one is not kept
#ifndef N48SC_SETS
#define N48SC_SETS  16384u       // sets of one generation
#define N48SC_SLOTS 32768u       // hash slots of one generation (a power of two, at least twice N48SC_SETS)
#endif
#define N48SC_WORDS (N48SC_SETS * 28u)   // key words of one generation
#define N48SC_TAIL  65536u       // a moving slot needs this many bytes after its offset
#define N48SC_MOVES UINT64_MAX   // the offset word of a moving slot

// The applications this runs in. One name for now: the slots that move (n48s_moving_slots) and the sizes above were measured in X-Plane.
static inline int n48sc_app(const char *name) { return name && !strcmp(name, "X-Plane"); }

typedef struct { uint32_t n; int over; uint64_t hash; uint64_t w[N48SC_KEYW]; } n48sc_key;
static inline void n48sc_begin(n48sc_key *k, uint64_t stage) { k->n = 1; k->over = stage == 0; k->hash = 0; k->w[0] = stage; }
static inline void n48sc_push(n48sc_key *k, uint64_t v) { if (k->n >= N48SC_KEYW) { k->over = 1; return; } k->w[k->n++] = v; }
static inline uint64_t n48sc_mix(uint64_t a, uint64_t b) { const __uint128_t m = (__uint128_t)a * b; return (uint64_t)m ^ (uint64_t)(m >> 64); }
static inline void n48sc_end(n48sc_key *k) {
    uint64_t h = 0x9E3779B97F4A7C15ull ^ k->n; uint32_t i = 0;
    for (; i + 1 < k->n; i += 2) h = n48sc_mix(k->w[i] ^ 0xA0761D6478BD642Full, k->w[i + 1] ^ h ^ 0xE7037ED1A0B428DBull);
    if (i < k->n) h = n48sc_mix(k->w[i] ^ 0xA0761D6478BD642Full, h ^ 0x8EBC6AF09C88C6E3ull);
    k->hash = h ? h : 1;
}

static inline int n48sc_moves(uint64_t off, uint64_t len, uint64_t align, uint64_t maxRange) {
    return off <= UINT32_MAX && len <= maxRange && off <= len && len - off >= N48SC_TAIL && !(align && off & (align - 1));
}

typedef struct { uint64_t hash, set; uint32_t at, n; } n48sc_ent;   // hash 0 = free
typedef struct {
    n48sc_ent *e; uint64_t *w; uint32_t count, used;
    uint64_t *pools; uint32_t npools, cpools; uint64_t open;   // open = the pool new sets come from (0 = none)
} n48sc_gen;
typedef struct { n48sc_gen g[2]; int cur; uint64_t id; uint32_t tick; } n48sc;   // id = the current generation's number

static inline int n48sc_init(n48sc *c) {
    memset(c, 0, sizeof *c); c->id = 1;
    for (int i = 0; i < 2; i++) { c->g[i].e = (n48sc_ent *)calloc(N48SC_SLOTS, sizeof(n48sc_ent)); c->g[i].w = (uint64_t *)malloc(N48SC_WORDS * sizeof(uint64_t)); if (!c->g[i].e || !c->g[i].w) return 0; }
    return 1;
}
static inline uint64_t n48sc_look(const n48sc_gen *g, const n48sc_key *k) {
    for (uint32_t i = (uint32_t)k->hash & (N48SC_SLOTS - 1); g->e[i].hash; i = (i + 1) & (N48SC_SLOTS - 1))
        if (g->e[i].hash == k->hash && g->e[i].n == k->n && !memcmp(g->w + g->e[i].at, k->w, (size_t)k->n * sizeof k->w[0])) return g->e[i].set;
    return 0;
}
// The set for this key, or 0. *old = it is in the previous generation. One in eight finds there is refused: the caller builds the set again
// in the current generation, so whatever is still in use has moved long before the previous generation goes.
static inline uint64_t n48sc_find(n48sc *c, const n48sc_key *k, int *old) {
    *old = 0; if (k->over) return 0;
    uint64_t s = n48sc_look(&c->g[c->cur], k); if (s) return s;
    s = n48sc_look(&c->g[c->cur ^ 1], k); if (!s) return 0;
    *old = 1; return (c->tick++ & 7u) == 0 ? 0 : s;
}
static inline int n48sc_full(const n48sc *c) { const n48sc_gen *g = &c->g[c->cur]; return g->count >= N48SC_SETS || g->used + N48SC_KEYW > N48SC_WORDS; }
// Remembers a written set. gen = the generation its pool belongs to: a set of a generation that is no longer the current one is not kept.
static inline int n48sc_keep(n48sc *c, const n48sc_key *k, uint64_t gen, uint64_t set) {
    n48sc_gen *g = &c->g[c->cur]; if (k->over || !set || gen != c->id || n48sc_full(c)) return 0;
    uint32_t i = (uint32_t)k->hash & (N48SC_SLOTS - 1); while (g->e[i].hash) i = (i + 1) & (N48SC_SLOTS - 1);
    memcpy(g->w + g->used, k->w, (size_t)k->n * sizeof k->w[0]);
    g->e[i] = (n48sc_ent){ k->hash, set, g->used, k->n }; g->used += k->n; g->count++; return 1;
}
static inline int n48sc_addpool(n48sc *c, uint64_t pool) {
    n48sc_gen *g = &c->g[c->cur];
    if (g->npools == g->cpools) { const uint32_t n = g->cpools ? g->cpools * 2 : 64; uint64_t *p = (uint64_t *)realloc(g->pools, n * sizeof *p); if (!p) return 0; g->pools = p; g->cpools = n; }
    g->pools[g->npools++] = pool; g->open = pool; return 1;
}
// The current generation becomes the previous one; `give` is called for every pool of the one that goes. A pool it refuses (returns 0) is
// carried into the new current generation (not opened, never reset here) and offered again when that one goes.
static inline void n48sc_turn(n48sc *c, int (*give)(uint64_t pool, void *ctx), void *ctx) {
    n48sc_gen *g = &c->g[c->cur ^ 1]; uint32_t kept = 0;
    for (uint32_t i = 0; i < g->npools; i++) if (!give(g->pools[i], ctx)) g->pools[kept++] = g->pools[i];
    memset(g->e, 0, N48SC_SLOTS * sizeof *g->e); g->count = g->used = 0; g->npools = kept; g->open = 0;
    c->cur ^= 1; c->id++;
}
#endif
