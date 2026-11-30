// Metal 119: the translator's memory-only store (pure C; host test tests/test-m119-xmem.c).
//
// The in-process translator keeps its results as files (<cache>/<sha>.spv + .meta.json, markers .inflight / .crash / .fail).
// A process whose sandbox allows no file write at all (Firefox's GPU process: its profile has no file-write rule) could
// therefore not translate anything: every pipeline of its OpenGL context failed and Apple's GL layer drew each call with
// its software renderer (Firefox 160, 2026-11-16: GPU process at 80 - 100 % of a core, killed by Firefox for not answering).
//
// For such a process the cache "directory" is the name "mem:<key>" and the files live here: name -> bytes, in this
// process only, never removed and never replaced (a pointer handed out stays valid for the life of the process, so a
// lookup needs no copy). There are no crash markers: a crash takes the store with it. Refusals (.fail) are kept, so a
// shader the translator refused is not translated again in the same process.
#pragma once
#include <pthread.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define N48XM_PREFIX    "mem:"
#define N48XM_BUCKETS   1024u
#define N48XM_NAME_MAX  96u                              // "<64 hex><ext>"; longer names are refused
#define N48XM_CAP       (256ull * 1024ull * 1024ull)     // all entries together; a put beyond it is refused (nothing is evicted)

typedef struct n48xm_ent { struct n48xm_ent *next; size_t len; char name[N48XM_NAME_MAX]; unsigned char data[]; } n48xm_ent;
typedef struct { pthread_mutex_t mu; n48xm_ent *b[N48XM_BUCKETS]; uint64_t bytes; uint32_t count; } n48xm_store;
#define N48XM_STORE_INIT { PTHREAD_MUTEX_INITIALIZER, { 0 }, 0, 0 }

static inline int n48xm_is(const char *dir) { return dir && strncmp(dir, N48XM_PREFIX, sizeof N48XM_PREFIX - 1) == 0; }
static inline uint32_t n48xm_hash(const char *s) { uint32_t h = 2166136261u; for (; *s; s++) { h ^= (unsigned char)*s; h *= 16777619u; } return h; }
static inline n48xm_ent *n48xm_find_locked(n48xm_store *s, const char *name) {
    for (n48xm_ent *e = s->b[n48xm_hash(name) % N48XM_BUCKETS]; e; e = e->next) if (!strcmp(e->name, name)) return e;
    return NULL;
}
// 1 = found (*data / *len are set when given; the bytes stay valid for the life of the process), 0 = not there.
static inline int n48xm_get(n48xm_store *s, const char *name, const void **data, size_t *len) {
    if (!s || !name || !name[0] || strlen(name) >= N48XM_NAME_MAX) return 0;
    pthread_mutex_lock(&s->mu);
    const n48xm_ent *e = n48xm_find_locked(s, name);
    if (e) { if (data) *data = e->data; if (len) *len = e->len; }
    pthread_mutex_unlock(&s->mu);
    return e != NULL;
}
static inline int n48xm_has(n48xm_store *s, const char *name) { return n48xm_get(s, name, NULL, NULL); }
// 0 = stored, or the name was there already (the FIRST content is kept: results are immutable); -1 = bad name, over the cap, or out of memory.
static inline int n48xm_put(n48xm_store *s, const char *name, const void *data, size_t len) {
    if (!s || !name || !name[0] || strlen(name) >= N48XM_NAME_MAX || (len && !data)) return -1;
    pthread_mutex_lock(&s->mu);
    int rc = 0;
    if (!n48xm_find_locked(s, name)) {
        n48xm_ent *e = NULL;
        if (len > N48XM_CAP || s->bytes + len > N48XM_CAP || !(e = (n48xm_ent *)malloc(sizeof *e + len))) rc = -1;
        else {
            const uint32_t h = n48xm_hash(name) % N48XM_BUCKETS;
            e->len = len; strlcpy(e->name, name, sizeof e->name); if (len) memcpy(e->data, data, len);
            e->next = s->b[h]; s->b[h] = e; s->bytes += len; s->count++;
        }
    }
    pthread_mutex_unlock(&s->mu);
    return rc;
}
// "<sha><ext>" -> out; 0 when it does not fit.
static inline size_t n48xm_name(char *out, size_t n, const char *sha, const char *ext) {
    if (!out || !n || !sha || !ext) return 0;
    const size_t a = strlen(sha), b = strlen(ext);
    if (a + b >= n || a + b >= N48XM_NAME_MAX) return 0;
    memcpy(out, sha, a); memcpy(out + a, ext, b + 1);
    return a + b;
}
// The one store of the process (the translator job and the bundle's lookups both use it).
static inline n48xm_store *n48xm_shared(void) { static n48xm_store s = N48XM_STORE_INIT; return &s; }
