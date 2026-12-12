// n48_fbcache.h: lifetime-safe, fence-gated LRU VkFramebuffer cache decisions as plain C
// (no Vulkan, no Foundation; host test: test-fbcache.c). Navi48CoreDevice.m does the Vulkan calls under ONE mutex.
//
// Invariants:
//  - Only framebuffers paired with a permanently cached VkRenderPass enter this cache.
//  - Keys match (rp, w, h, layers, natt, views[0..natt-1], texUid[0..natt-1]).
//  - LRU eviction moves the displaced framebuffer into a fence-gated retire list stamped with `submitted`;
//    it is destroyed only once `completed >= stamp`. If growing the retire list fails (OOM), eviction is
//    aborted with the LRU slot preserved intact so no VkFramebuffer handle is leaked.
//  - Eager texture eviction (called from -[N48Texture dealloc] BEFORE vkDestroyImageView) removes every live AND
//    retired framebuffer referencing `texUid` and returns those handles for immediate destruction (safe because
//    every command buffer referencing that texture retained it until GPU completion).
#ifndef N48_FBCACHE_H
#define N48_FBCACHE_H
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#ifndef N48FB_REALLOC
#define N48FB_REALLOC realloc
#endif

#define N48FB_CAP     64u
#define N48FB_MAX_ATT 9u

typedef struct {
    uint64_t rp;
    uint32_t w, h, layers, natt;
    uint64_t views[N48FB_MAX_ATT];
    uint64_t uids[N48FB_MAX_ATT];
} n48fb_key;

typedef struct {
    int used;
    uint64_t hash;
    n48fb_key k;
    uint64_t fb;
    uint64_t use;
} n48fb_ent;

typedef struct {
    uint64_t fb;
    uint64_t stamp;
    uint32_t natt;
    uint64_t uids[N48FB_MAX_ATT];
} n48fb_ret;

typedef struct {
    int on;
    n48fb_ent e[N48FB_CAP];
    uint32_t n;
    uint64_t clk;
    n48fb_ret *rt;
    size_t nrt, crt;
    uint64_t hits, misses, evicts, texEvicts, retired, destroyed;
} n48fb_cache;

static inline void n48fb_init(n48fb_cache *c, int on) { memset(c, 0, sizeof *c); c->on = on; }
static inline void n48fb_destroy(n48fb_cache *c) { free(c->rt); memset(c, 0, sizeof *c); }

static inline uint64_t n48fb_hash(const n48fb_key *k) {
    uint64_t h = 14695981039346656037ull;
    h ^= k->rp; h *= 1099511628211ull;
    h ^= ((uint64_t)k->w << 32) | k->h; h *= 1099511628211ull;
    h ^= ((uint64_t)k->layers << 32) | k->natt; h *= 1099511628211ull;
    for (uint32_t i = 0; i < k->natt && i < N48FB_MAX_ATT; i++) {
        h ^= k->views[i]; h *= 1099511628211ull;
        h ^= k->uids[i];  h *= 1099511628211ull;
    }
    return h;
}

static inline int n48fb_key_eq(const n48fb_key *a, const n48fb_key *b) {
    if (a->rp != b->rp || a->w != b->w || a->h != b->h || a->layers != b->layers || a->natt != b->natt) return 0;
    for (uint32_t i = 0; i < a->natt && i < N48FB_MAX_ATT; i++)
        if (a->views[i] != b->views[i] || a->uids[i] != b->uids[i]) return 0;
    return 1;
}

static inline int n48fb_has_uid(const uint64_t *uids, uint32_t natt, uint64_t uid) {
    for (uint32_t i = 0; i < natt && i < N48FB_MAX_ATT; i++) if (uids[i] == uid) return 1;
    return 0;
}

// Appends `fb` to the fence-gated retire list. Returns 1 on success, 0 if realloc fails (list left unchanged).
static inline int n48fb_retire_push(n48fb_cache *c, uint64_t fb, uint64_t stamp, const uint64_t *uids, uint32_t natt) {
    if (!fb) return 1;
    if (c->nrt == c->crt) {
        size_t nc = c->crt ? c->crt * 2 : 16;
        if (nc < c->crt || nc > SIZE_MAX / sizeof *c->rt) return 0;
        n48fb_ret *nr = (n48fb_ret *)N48FB_REALLOC(c->rt, nc * sizeof *nr);
        if (!nr) return 0;
        c->rt = nr; c->crt = nc;
    }
    n48fb_ret *r = &c->rt[c->nrt++];
    r->fb = fb; r->stamp = stamp; r->natt = natt < N48FB_MAX_ATT ? natt : N48FB_MAX_ATT;
    for (uint32_t i = 0; i < r->natt; i++) r->uids[i] = uids[i];
    c->retired++;
    return 1;
}

static inline uint64_t n48fb_find(n48fb_cache *c, const n48fb_key *k) {
    if (!c->on || !k->rp || !k->natt || k->natt > N48FB_MAX_ATT) return 0;
    const uint64_t h = n48fb_hash(k);
    for (uint32_t i = 0; i < c->n; i++) {
        if (c->e[i].used && c->e[i].hash == h && n48fb_key_eq(&c->e[i].k, k)) {
            c->e[i].use = ++c->clk; c->hits++; return c->e[i].fb;
        }
    }
    c->misses++;
    return 0;
}

// Inserts `fb` for key `k`. Returns 1 if `fb` was adopted by the cache, or 0 if not adopted:
//  - *existing != 0: `k` already existed; caller destroys its duplicate `fb` and uses *existing.
//  - *existing == 0: cache is off, key invalid, or retire-list growth failed (OOM); caller retains
//    ownership of `fb` (e.g. uncached command-buffer lifetime) and the displaced LRU slot stays intact.
static inline int n48fb_put(n48fb_cache *c, const n48fb_key *k, uint64_t fb, uint64_t stamp, uint64_t *existing) {
    if (existing) *existing = 0;
    if (!c->on || !fb || !k->rp || !k->natt || k->natt > N48FB_MAX_ATT) return 0;
    const uint64_t h = n48fb_hash(k);
    for (uint32_t i = 0; i < c->n; i++) {
        if (c->e[i].used && c->e[i].hash == h && n48fb_key_eq(&c->e[i].k, k)) {
            c->e[i].use = ++c->clk;
            if (existing) *existing = c->e[i].fb;
            return 0;
        }
    }
    uint32_t slot = c->n;
    if (slot < N48FB_CAP) {
        c->n++;
    } else {
        slot = 0;
        for (uint32_t i = 1; i < N48FB_CAP; i++) if (c->e[i].use < c->e[slot].use) slot = i;
        if (!n48fb_retire_push(c, c->e[slot].fb, stamp, c->e[slot].k.uids, c->e[slot].k.natt)) return 0;
        c->evicts++;
    }
    c->e[slot].used = 1;
    c->e[slot].hash = h;
    c->e[slot].k = *k;
    c->e[slot].fb = fb;
    c->e[slot].use = ++c->clk;
    return 1;
}

// Evicts every live AND retired framebuffer referencing `uid`, writing handles to `out[0..maxOut-1]`.
// Caller loops until 0 is returned and destroys every handle outside the lock before vkDestroyImageView.
static inline uint32_t n48fb_evict_tex(n48fb_cache *c, uint64_t uid, uint64_t *out, uint32_t maxOut) {
    if (!c->on || !uid || !out || !maxOut) return 0;
    uint32_t got = 0;
    for (uint32_t i = 0; i < c->n && got < maxOut; ) {
        if (c->e[i].used && n48fb_has_uid(c->e[i].k.uids, c->e[i].k.natt, uid)) {
            out[got++] = c->e[i].fb;
            c->texEvicts++; c->destroyed++;
            c->e[i] = c->e[--c->n];
            c->e[c->n].used = 0;
        } else i++;
    }
    for (size_t i = 0; i < c->nrt && got < maxOut; ) {
        if (n48fb_has_uid(c->rt[i].uids, c->rt[i].natt, uid)) {
            out[got++] = c->rt[i].fb;
            c->destroyed++;
            c->rt[i] = c->rt[--c->nrt];
        } else i++;
    }
    return got;
}

// Pops retired (LRU-evicted) framebuffers whose fence stamp <= completed. Caller destroys outside the lock.
static inline uint32_t n48fb_pop_retired(n48fb_cache *c, uint64_t completed, uint64_t *out, uint32_t maxOut) {
    if (!c->on || !c->nrt || !out || !maxOut) return 0;
    uint32_t got = 0;
    for (size_t i = 0; i < c->nrt && got < maxOut; ) {
        if (c->rt[i].stamp <= completed) {
            out[got++] = c->rt[i].fb;
            c->destroyed++;
            c->rt[i] = c->rt[--c->nrt];
        } else i++;
    }
    return got;
}
#endif
