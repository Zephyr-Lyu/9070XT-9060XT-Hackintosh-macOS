// n48_impcache.h: P4 decisions as plain C (no Vulkan, no Foundation; host test: test-impcache.c). Navi48CoreImport.m does the Vulkan / IOSurface calls and holds ONE mutex
// around every call into this header. Time is a parameter (ns) so the tests control it.
//
//  (A) IMPORT CACHE.  One host import (a VkDeviceMemory over the whole IOSurface allocation) is shared by all live textures of the same IOSurface. Key: (IOSurface id,
//      base address, import size). Each entry is refcounted by textures. When the last texture lets go the entry stays cached (unused) for N48IC_IDLE_NS, and the cache
//      keeps at most N48IC_CAP bytes of UNUSED entries (oldest unused evicted first). An entry whose id comes back with another base or size is marked stale: it can no
//      longer be matched, and is released as soon as its last texture lets go. Memory the cache gives up goes to a release queue; every item carries a fence stamp
//      (the P1 `submitted` serial at the moment it was given up, 0 when the pool is OFF) and n48ic_pop hands it out only when `completed` >= stamp. The cache never
//      calls Vulkan: the caller drains the queue (vkFreeMemory + CFRelease of the entry's owner) outside its mutex.
//  (B) CLASSIFY CACHE.  The display-surface verdict per IOSurface id (positive and negative), key (id, base, w, h, bpr, alloc), 64 entries, LRU. A lookup with the same id
//      but another key invalidates the entry (counted as a mismatch) and misses.
#ifndef N48_IMPCACHE_H
#define N48_IMPCACHE_H
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

// ---- build 16 (app-fix round 1, P5) -------------------------------------------------------------------------------------------------
// F2: the import cache is ON by default (one import per IOSurface instead of one per texture wrapper). The file /private/tmp/n48m-noimpcache is a KILL file (killedStat = it exists); the old presence
// file /private/tmp/n48m-impcache is no longer read. n48ic_default_on is what Navi48CoreImport.m's latch calls.
static inline int n48ic_default_on(int killedStat) { return killedStat ? 0 : 1; }
// F1: what a texture does when the import of its IOSurface is refused (out of the kernel's import budget, a bad range): NEVER return nil (SkyLight aborts on a nil texture: AbortWithTextureInfo).
// 0 = imported, go on; 1 = fall back to the GPU-only image (the "baseless" path: the captured content is blank, the process stays up). Applies to every process that gets an import failure.
#define N48F1_GO 0
#define N48F1_FALLBACK 1
static inline int n48f1_action(int vkResult) { return vkResult == 0 ? N48F1_GO : N48F1_FALLBACK; }
// Test hook N48M_TEST_IMPORT_FAIL_EVERY=<n> (root + N48M_ALLOW=1 only): every n-th import attempt fails as if the kernel refused it. every == 0: never. *ctr counts attempts.
static inline int n48f1_inject(unsigned every, unsigned long *ctr) { if (!every) return 0; return (++*ctr % every) == 0; }

// 2 s -> 5 s, and the cap below 1536 -> 3072 MiB. What the surfaces really are (vmmap of Edge's GPU process): Chromium
// keeps a RING of 26 window surfaces (6016x2688 BGRA = 61.7 MiB each, 1.6 GB) and draws every frame into the next one. One turn of the ring is
// 26 frames: 0.4 s at 60 fps but 2 s at the 13 fps a mostly static page is redrawn with, and its size was just above the 1536 MiB of Metal 110:
// both rules let a surface go a moment before its turn came again, in WindowServer and in the browser's own GPU process (which draws into them).
// A full-screen window makes the ring 26 x 81.6 MiB = 2.1 GiB. The kernel's per-client import cap is 4 GiB.
// BACK to 2 s and 512 MiB. The "ring" above was a misreading: those 26 (then 52) surfaces were this cache's own
// unused set in the browser's GPU process (cap / surface size). Chromium makes NEW window surfaces in bursts and never shows them again, so
// a larger cache only kept up to 3 GiB of dead surfaces wired in WindowServer and again in the browser (card: unused 2.7 - 3.1 GiB, 20
// imports a second all the same). What made a miss expensive was the kernel (15 872 fenced page-table stores per 62 MiB surface), fixed in
// Bringup 0.0.952: map + unmap went from 81 on-CPU samples in 5 s to 8.
// 5 s and 2048 MiB. Metal 113's return to 512 MiB / 2 s was WORSE on the card: WindowServer imported 44 - 54
// surfaces a second while a browser redrew (10 - 20 with the 3 GiB cache of Metal 112, which the user had called better), the desktop
// stuttered, and 22 imports failed in a minute (each failure flushed the whole cache). Metal 112's 3 GiB was too close to the kernel's
// 4 GiB per-client import cap (refusals -> whole-cache flush -> a hitch at every new tab). 2 GiB of unused imports + what is in use
// stays about 1 GiB under that cap; and a refused import now gives back only the oldest unused ones (n48ic_flush_some), not everything.
#ifndef N48IC_IDLE_NS
#define N48IC_IDLE_NS  5000000000ULL
#endif
// 128 -> 512 MiB of UNUSED imports. CoreDisplay asks for a new texture of each display surface every frame; between two frames the
// surface's import is "unused" and lives here. With the scaled modes one display surface is 59 / 82 / 102 MB: 128 MiB held two, one, one of the
// three, so the others were imported again for every frame (about 100 kernel imports a second, each wiring and mapping up to 25 000 pages):
// ~25 frames a second reached the panel and the pointer lagged (2026-11-11 12:47). 512 MiB holds the three display surfaces of the largest
// mode with room for window surfaces. The idle rule (2 s) is unchanged; the kernel's per-client import cap is 4 GiB.
// 512 MiB -> 1536 MiB. A 4K video sends WindowServer a new surface per picture out of the decoder's pool (about
// 21 MiB each on average with the display surfaces); 512 MiB held only ~0.3 s of them, the pool's cycle is longer, so 20 - 28 pictures a second
// were imported again and their imports destroyed (card: created +216 / cap-evicted +216 per 10 s; ~2 ms of kernel CPU for the map and ~2 ms
// for the unmap of each, 13 % of a core in WindowServer + the main thread waiting). With smaller pictures the cap never bound and the same
// playback imported nothing (created +0). 1536 MiB holds the pictures of the 2 s idle window of a 4K 30 fps video and most of a 4K 60 fps one.
#ifndef N48IC_CAP
#define N48IC_CAP      (2048ULL << 20)
#endif

typedef struct { uint32_t id; uint64_t base, size; void *mem, *owner; int refs, stale; uint64_t lastUnref; int proven; int quick; } n48ic_ent;   // proven: Metal 126; quick: Metal 246
typedef struct { void *mem, *owner; uint64_t size, stamp; } n48ic_rel;
typedef struct {
    int on; n48ic_ent *e; size_t n, c; uint64_t cachedBytes, liveBytes;   // cachedBytes = unused entries; liveBytes = every entry (what the kernel holds for us)
    n48ic_rel *rl; size_t nrl, crl;
    uint64_t created, reused, evIdle, evCap, evStale, evFlush, mismatches;
    int twoClass; uint64_t cachedUnproven, evUnprovenCap, evUnprovenIdle, proved;   // Metal 126 (below); cachedUnproven is part of cachedBytes
    uint64_t idleNs;   // Idle time of a (proven / one-class) unused entry; N48IC_IDLE_NS unless the process sets another
} n48ic_cache;

// TWO CLASSES OF UNUSED IMPORTS (switch c->twoClass; Navi48CoreImport.m sets it for every process except
// WindowServer). Measured in a browser's GPU process (Edge, tab switching at 6016x3384, the bundle's own T1 line): 943 imports made,
// 9 reused, 1.5 - 1.9 GiB of UNUSED imports held all the time. Chromium wraps each of its surfaces once and never again, so there the
// 2 GiB / 5 s cache only keeps dead surfaces wired; with what is in use and what waits to be freed the process sat AT the kernel's
// 4 GiB per-client import cap (561 refused imports in four short runs, each one a flush and a retry = a hitch).
//   * an entry is PROVEN once it was taken again after having been unused (a real reuse over time; a second texture of a surface that
//     is still in use proves nothing). Proven entries are kept exactly as before: N48IC_IDLE_NS, inside N48IC_CAP.
//   * an entry never taken again is UNPROVEN: kept N48IC_LOW_IDLE_NS, and at most N48IC_LOW_CAP bytes of them (oldest first out).
// So a pool that comes round again (video pictures, a swap chain) keeps the large cache and is not pushed out by one-shot surfaces,
// and one-shot surfaces live 1 s instead of 5 s and take at most 1 GiB instead of 2 GiB. To be proven a pool must come round ONCE
// within N48IC_LOW_IDLE_NS while everything unproven that passed in between stays under N48IC_LOW_CAP: 20 pictures of 4K 10-bit are
// 480 MiB and a browser adds about 300 - 550 MiB of one-shot surfaces a second (measured 31 imports a second, 9.4 MiB on average),
// which is why the unproven budget is not smaller. The surface ID cannot tell a new surface from an old one (the kernel hands out the
// lowest free ID and the same address again at once: c4/vtpv/ids), so "would the large cache have hit" cannot be asked afterwards:
// the proof is taken from real hits only. WindowServer keeps ONE class: its decoder pictures come round after seconds and gigabytes
// , which no unproven budget below the old cap would let through.
#define N48IC_LOW_IDLE_NS   1000000000ULL
#define N48IC_LOW_CAP       (1024ULL << 20)
// An entry can be put in the unproven class on its own (quick = 1) in a ONE-class cache: WindowServer marks the
// single-plane (RGBA / BGRA) surfaces it imports, so its decoder pictures (planar YUV, Metal 110) keep the one-class rule.
static inline int n48ic_is_unproven(const n48ic_cache *c, const n48ic_ent *e) { return (c->twoClass || e->quick) && !e->proven; }
// An UNUSED entry leaves the unused set (it is taken again, or it is given up).
static inline void n48ic_cached_sub(n48ic_cache *c, const n48ic_ent *e) { c->cachedBytes -= e->size; if (n48ic_is_unproven(c, e)) c->cachedUnproven -= e->size; }

static inline void n48ic_init(n48ic_cache *c, int on) { memset(c, 0, sizeof *c); c->on = on; c->idleNs = N48IC_IDLE_NS; }
static inline void n48ic_destroy(n48ic_cache *c) { free(c->e); free(c->rl); { int on = c->on; uint64_t idle = c->idleNs; memset(c, 0, sizeof *c); c->on = on; c->idleNs = idle; } }
static inline void n48ic_release_ent(n48ic_cache *c, size_t i, uint64_t stamp) {   // moves entry i to the release queue
    if (c->nrl == c->crl) { c->crl = c->crl ? c->crl * 2 : 16; c->rl = (n48ic_rel *)realloc(c->rl, c->crl * sizeof *c->rl); }
    c->rl[c->nrl++] = (n48ic_rel){ c->e[i].mem, c->e[i].owner, c->e[i].size, stamp };
    c->liveBytes -= c->e[i].size;
    memmove(&c->e[i], &c->e[i + 1], (c->n - i - 1) * sizeof *c->e); c->n--;
}
// Unused entries unused for > N48IC_IDLE_NS (an unproven one: > N48IC_LOW_IDLE_NS) go to the release queue.
static inline void n48ic_trim(n48ic_cache *c, uint64_t now, uint64_t stamp) {
    if (!c->on) return;
    for (size_t i = 0; i < c->n;) {
        const int unp = n48ic_is_unproven(c, &c->e[i]);
        if (c->e[i].refs == 0 && !c->e[i].stale && now > c->e[i].lastUnref && now - c->e[i].lastUnref > (unp ? N48IC_LOW_IDLE_NS : (c->idleNs ? c->idleNs : N48IC_IDLE_NS))) { n48ic_cached_sub(c, &c->e[i]); c->evIdle++; if (unp) c->evUnprovenIdle++; n48ic_release_ent(c, i, stamp); }
        else i++;
    }
}
// Every unused entry (out of kernel imports): returns how many were queued.
static inline size_t n48ic_flush(n48ic_cache *c, uint64_t stamp) {
    size_t k = 0;
    if (!c->on) return 0;
    for (size_t i = 0; i < c->n;) { if (c->e[i].refs == 0 && !c->e[i].stale) { n48ic_cached_sub(c, &c->e[i]); c->evFlush++; k++; n48ic_release_ent(c, i, stamp); } else i++; }
    return k;
}
// After a refused import give back the OLDEST unused entries until at least `want` bytes are queued (not the whole cache:
// freeing everything on the caller's thread was a visible hitch). Returns how many were queued.
static inline size_t n48ic_flush_some(n48ic_cache *c, uint64_t stamp, uint64_t want) {
    size_t k = 0; uint64_t freed = 0;
    if (!c->on) return 0;
    while (freed < want) {
        size_t o = c->n;
        for (size_t i = 0; i < c->n; i++) if (c->e[i].refs == 0 && !c->e[i].stale && (o == c->n || c->e[i].lastUnref < c->e[o].lastUnref)) o = i;
        if (o == c->n) break;
        freed += c->e[o].size; n48ic_cached_sub(c, &c->e[o]); c->evFlush++; k++; n48ic_release_ent(c, o, stamp);
    }
    return k;
}
// Room under the kernel's per-client import cap. The kernel refuses an import that would take one client past 4 GiB; a
// browser's GPU process gets there (2 GiB of unused imports + what is in use + imports released but not freed yet: Edge, 10 refusals in
// 51 minutes on Metal 117, each one a failed kernel call followed by freeing everything queued in one go). The bundle now keeps its own
// total N48IC_HEADROOM under the cap: before an import that would pass that line it gives back the oldest unused imports, just enough plus
// N48IC_ROOM_SLACK (so that a burst of new surfaces does this once per few imports, not at every one). The refusal path stays as the net.
#define N48IC_KERNEL_CAP  (4096ULL << 20)
#define N48IC_HEADROOM    (512ULL << 20)
#define N48IC_ROOM_SLACK  (256ULL << 20)
// held = bytes this process has imported in all (in use + cached + released but not yet freed), ask = the new import.
// Returns how many bytes to give back first; 0 when there is room.
static inline uint64_t n48ic_room_needed(uint64_t held, uint64_t ask) {
    const uint64_t line = N48IC_KERNEL_CAP - N48IC_HEADROOM;
    if (ask > line || held > UINT64_MAX - ask) return held;          // absurd request: give back all there is, the kernel decides
    if (held + ask <= line) return 0;
    const uint64_t over = held + ask - line;
    return over > UINT64_MAX - N48IC_ROOM_SLACK ? over : over + N48IC_ROOM_SLACK;
}
// Bytes sitting in the release queue (given back by the cache, not freed yet).
static inline uint64_t n48ic_queued_bytes(const n48ic_cache *c) { uint64_t b = 0; for (size_t i = 0; i < c->nrl; i++) b += c->rl[i].size; return b; }
// 1 = hit (*mem is the shared import, one more reference taken). 0 = miss (the caller imports and calls n48ic_add). Entries of the same id with another base/size become stale.
static inline int n48ic_acquire(n48ic_cache *c, uint32_t id, uint64_t base, uint64_t size, uint64_t now, uint64_t stamp, void **mem) {
    n48ic_trim(c, now, stamp);
    int hit = 0;
    for (size_t i = 0; i < c->n;) {
        n48ic_ent *e = &c->e[i];
        if (e->id != id || e->stale) { i++; continue; }
        if (e->base == base && e->size == size) {
            if (e->refs == 0) { n48ic_cached_sub(c, e); if (!e->proven) { e->proven = 1; c->proved++; } }   // Taken again after being unused = proven
            e->refs++; *mem = e->mem; c->reused++; hit = 1; i++; continue;
        }
        c->mismatches++;
        if (e->refs == 0) { n48ic_cached_sub(c, e); c->evStale++; n48ic_release_ent(c, i, stamp); }
        else { e->stale = 1; i++; }
    }
    return hit;
}
// A fresh import, one reference (the texture that made it).
static inline void n48ic_add(n48ic_cache *c, uint32_t id, uint64_t base, uint64_t size, void *mem, void *owner) {
    if (c->n == c->c) { c->c = c->c ? c->c * 2 : 16; c->e = (n48ic_ent *)realloc(c->e, c->c * sizeof *c->e); }
    c->e[c->n++] = (n48ic_ent){ id, base, size, mem, owner, 1, 0, 0, 0, 0 };
    c->liveBytes += size; c->created++;
}
// A texture lets go of `mem`. Returns 1 if the entry was found.
static inline int n48ic_unref(n48ic_cache *c, void *mem, uint64_t now, uint64_t stamp) {
    for (size_t i = 0; i < c->n; i++) if (c->e[i].mem == mem) {
        if (c->e[i].refs > 0) c->e[i].refs--;
        if (c->e[i].refs == 0) {
            if (c->e[i].stale) { c->evStale++; n48ic_release_ent(c, i, stamp); }
            else {
                c->e[i].lastUnref = now; c->cachedBytes += c->e[i].size;
                if (n48ic_is_unproven(c, &c->e[i])) c->cachedUnproven += c->e[i].size;
                while (c->cachedUnproven > N48IC_LOW_CAP) {   // The oldest UNPROVEN unused first, inside their own budget
                    size_t o = c->n; for (size_t k = 0; k < c->n; k++) if (c->e[k].refs == 0 && !c->e[k].stale && n48ic_is_unproven(c, &c->e[k]) && (o == c->n || c->e[k].lastUnref < c->e[o].lastUnref)) o = k;   // Only the unproven CLASS (was: every entry not proven)
                    if (o == c->n) break;
                    n48ic_cached_sub(c, &c->e[o]); c->evCap++; c->evUnprovenCap++; n48ic_release_ent(c, o, stamp);
                }
                while (c->cachedBytes > N48IC_CAP) {   // oldest unused first
                    size_t o = c->n; for (size_t k = 0; k < c->n; k++) if (c->e[k].refs == 0 && !c->e[k].stale && (o == c->n || c->e[k].lastUnref < c->e[o].lastUnref)) o = k;
                    if (o == c->n) break;
                    n48ic_cached_sub(c, &c->e[o]); c->evCap++; n48ic_release_ent(c, o, stamp);
                }
            }
        }
        return 1;
    }
    return 0;
}
// Pops one released import whose fence stamp the pool has cleared. 1 and *o, or 0.
static inline int n48ic_pop(n48ic_cache *c, uint64_t completed, n48ic_rel *o) {
    for (size_t i = 0; i < c->nrl; i++) if (c->rl[i].stamp <= completed) {
        *o = c->rl[i]; memmove(&c->rl[i], &c->rl[i + 1], (c->nrl - i - 1) * sizeof *c->rl); c->nrl--; return 1;
    }
    return 0;
}
static inline size_t n48ic_unused(const n48ic_cache *c) { size_t k = 0; for (size_t i = 0; i < c->n; i++) k += c->e[i].refs == 0 && !c->e[i].stale; return k; }
// Metal 294: 1 when the live import of (id, size) is in the unproven class (first-time / never reused across texture lifecycles).
// Transient one-shot IOSurfaces (e.g. Chromium's per-frame 20 MiB surfaces) stay unproven and skip allocating 20 MiB VRAM shadows.
static inline int n48ic_id_unproven(const n48ic_cache *c, uint32_t id, uint64_t size) {
    if (!c->on) return 0;
    for (size_t i = 0; i < c->n; i++) {
        const n48ic_ent *e = &c->e[i];
        if (!e->stale && e->id == id && e->size == size) return n48ic_is_unproven(c, e);
    }
    return 0;
}

// ---- (B) classify cache -------------------------------------------------------------------------------------------------------
#define N48CC_N 64
typedef struct { int valid, verdict; uint32_t id; uint64_t base, w, h, bpr, alloc, use; } n48cc_ent;
typedef struct { n48cc_ent e[N48CC_N]; uint64_t tick, hits, misses, mismatches; } n48cc;
// 1 = hit (*verdict). 0 = miss (same id with another key: the entry is dropped and counted as a mismatch).
static inline int n48cc_lookup(n48cc *c, uint32_t id, uint64_t base, uint64_t w, uint64_t h, uint64_t bpr, uint64_t alloc, int *verdict) {
    for (int i = 0; i < N48CC_N; i++) if (c->e[i].valid && c->e[i].id == id) {
        n48cc_ent *e = &c->e[i];
        if (e->base == base && e->w == w && e->h == h && e->bpr == bpr && e->alloc == alloc) { e->use = ++c->tick; *verdict = e->verdict; c->hits++; return 1; }
        e->valid = 0; c->mismatches++;
    }
    c->misses++; return 0;
}
static inline void n48cc_put(n48cc *c, uint32_t id, uint64_t base, uint64_t w, uint64_t h, uint64_t bpr, uint64_t alloc, int verdict) {
    int v = -1;
    for (int i = 0; i < N48CC_N; i++) if (!c->e[i].valid) { v = i; break; }
    if (v < 0) { v = 0; for (int i = 1; i < N48CC_N; i++) if (c->e[i].use < c->e[v].use) v = i; }
    c->e[v] = (n48cc_ent){ 1, verdict, id, base, w, h, bpr, alloc, ++c->tick };
}
#endif
