// n48_spvcanon.h: the Position canonicaliser (Metal 174, 21 Nov 2026). Pure C, no Vulkan, host-testable (lol-test/xl/canon-test.c).
//
// Why: a depth pre-pass and the colour pass after it (depth compare Equal, no bias) draw the same mesh with two DIFFERENT vertex functions,
// and the depths must be bit-identical. A Direct3D-bytecode port (Rise of the Tomb Raider) writes the same position arithmetic in both, but
// the Metal compiler's fast-math reassociation leaves the two functions with their float additions in a different order
// (((x*M0 + y*M1) + z*M2) + M3 in one, ((y*M1 + M3) + x*M0) + z*M2 in the other), vectors assembled through different shuffles, and dot
// products next to explicit sums. Evaluated as written the results differ in the last bits and the Equal test throws fragments away in
// patches (Lara's trousers: black blotches with hatched edges; "the lighting is broken" wherever a mesh has such a pair of functions).
//
// What: in everything that feeds the value stored to the Position built-in of a vertex module
//   * every chain of OpFAdd is rebuilt as ONE left-to-right sum whose terms are ordered by a structural hash, and
//   * every OpDot and every fused multiply-add becomes explicit products that are terms of the same kind of sum.
// The hash is computed per vector COMPONENT and is independent of result ids, of the order of additions, of the operand order of commutative
// operations, and of how a vector was put together (shuffles, inserts, extracts, constructs, merges of equal values are looked through);
// loads are identified by their variable's decorations (binding, location, built-in) and their access-chain indices. Two functions whose
// position is the same expression up to those freedoms therefore end up executing the same operations in the same order; together with the
// Invariant decoration, which makes the backend evaluate them exactly as written, the positions are bit-identical.
// A module the pass does not fully understand is returned unchanged (NULL): nothing is ever rewritten on a guess.
#ifndef N48_SPVCANON_H
#define N48_SPVCANON_H
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    const uint32_t *w; size_t nw; uint32_t bound;
    uint32_t *def;                 // word offset of the instruction that defines an id (0 = none)
    uint64_t *dh;                  // decorations of an id, hashed (order independent)
    uint64_t *hc; uint8_t *st;     // [bound * 4]: per-component hash; 0 none, 1 in progress, 2 done
    uint64_t *hs; uint8_t *hsst;   // [bound]: structural hash (types, pointers, whole values)
    uint32_t depth; int fail;
    uint32_t glsl, f32;            // the GLSL.std.450 import and the 32-bit float type (0 = none)
    // Two hashes. The pre-pass and the colour pass may take the SAME vertex data through different attribute locations (their
    // pipelines have different vertex descriptors), so the order of a sum is decided first by a hash that ignores the location of a vertex
    // input (noloc = 1) and only between equal ones by the hash that includes it (noloc = 0). Each has its own memo tables (n48cn_mode).
    uint64_t *dhn; int noloc;
    struct { uint64_t *hc; uint8_t *st; uint64_t *hs; uint8_t *hsst; } memo[2];
} n48cn_t;
static inline void n48cn_mode(n48cn_t *c, int noloc) { c->noloc = noloc; c->hc = c->memo[noloc].hc; c->st = c->memo[noloc].st; c->hs = c->memo[noloc].hs; c->hsst = c->memo[noloc].hsst; }

enum { N48CN_MAXLEAVES = 128, N48CN_MAXDEPTH = 1500 };

static inline uint64_t n48cn_mix(uint64_t h, uint64_t v) {
    h ^= v + 0x9e3779b97f4a7c15ull + (h << 6) + (h >> 2); h *= 0xff51afd7ed558ccdull; h ^= h >> 33; return h;
}
static inline uint64_t n48cn_tag(const char *s) { uint64_t h = 1469598103934665603ull; while (*s) { h ^= (uint8_t)*s++; h *= 1099511628211ull; } return h; }
static inline void n48cn_sort(uint64_t *a, size_t n) { for (size_t i = 1; i < n; i++) { uint64_t v = a[i]; size_t j = i; while (j && a[j - 1] > v) { a[j] = a[j - 1]; j--; } a[j] = v; } }
static inline uint64_t n48cn_set(uint64_t tag, uint64_t *a, size_t n) { n48cn_sort(a, n); uint64_t h = tag; for (size_t i = 0; i < n; i++) h = n48cn_mix(h, a[i]); return n48cn_mix(h, n); }

static inline uint32_t n48cn_op(const n48cn_t *c, uint32_t id) { return (id < c->bound && c->def[id]) ? (c->w[c->def[id]] & 0xffffu) : 0u; }
static inline uint32_t n48cn_len(const n48cn_t *c, uint32_t id) { return c->w[c->def[id]] >> 16; }
static inline uint32_t n48cn_arg(const n48cn_t *c, uint32_t id, uint32_t k) { return c->w[c->def[id] + k]; }   // word k of the defining instruction
static inline uint32_t n48cn_width_of_type(const n48cn_t *c, uint32_t t) { return n48cn_op(c, t) == 23u ? n48cn_arg(c, t, 3) : 1u; }
static inline uint32_t n48cn_tw(const n48cn_t *c, uint32_t id) {   // components of a value
    const uint32_t op = n48cn_op(c, id);
    if (!op || (op >= 19u && op <= 33u)) return 1u;
    const uint32_t n = n48cn_width_of_type(c, n48cn_arg(c, id, 1)); return n >= 1u && n <= 4u ? n : 1u;
}
static uint64_t n48cn_hc(n48cn_t *c, uint32_t id, uint32_t k);
// A sum is an OpFAdd, a fused multiply-add (GLSL.std.450 Fma: a * b + c) or a float dot product. One of two vertex functions of
// the same mesh may be written with fma and the other with separate products and sums (far terrain of Rise of the Tomb Raider: the pre-pass
// M3 + fma(z, M2, fma(x, M0, y * M1)), the colour pass ((M1 * y + M0 * x) + M2 * z) + M3); a fused product is not rounded, so the two differ
// in the last bits. Both are therefore brought to the same form: products on their own, then one ordered sum.
// A term of a sum is a value, the product a * b of an Fma, or product j of a dot product (the two kinds of product get an id of their own).
typedef uint64_t n48cn_leaf;
#define N48CN_LF(kind, j, id) (((uint64_t)(kind) << 32) | ((uint64_t)(j) << 40) | (uint64_t)(id))
static inline int n48cn_isfma(const n48cn_t *c, uint32_t x) { return c->glsl && n48cn_op(c, x) == 12u && n48cn_len(c, x) == 8u && n48cn_arg(c, x, 3) == c->glsl && n48cn_arg(c, x, 4) == 50u; }
static inline int n48cn_isdot(const n48cn_t *c, uint32_t x) {
    if (!c->f32 || n48cn_op(c, x) != 148u || n48cn_len(c, x) != 5u || n48cn_arg(c, x, 1) != c->f32) return 0;
    const uint32_t wd = n48cn_tw(c, n48cn_arg(c, x, 3)); return wd >= 2u && wd <= 4u && n48cn_tw(c, n48cn_arg(c, x, 4)) == wd;
}
static inline int n48cn_issum(const n48cn_t *c, uint32_t x) { return n48cn_op(c, x) == 129u || n48cn_isfma(c, x) || n48cn_isdot(c, x); }
// The terms of a sum, looked through nested sums. 0 = too many.
static inline int n48cn_flat(const n48cn_t *c, uint32_t id, n48cn_leaf *out, size_t *n) {
    uint32_t stack[N48CN_MAXLEAVES + 8]; size_t sp = 0; stack[sp++] = id;
    while (sp) {
        const uint32_t x = stack[--sp];
        if (n48cn_op(c, x) == 129u) { if (sp + 2 > N48CN_MAXLEAVES) return 0; stack[sp++] = n48cn_arg(c, x, 4); stack[sp++] = n48cn_arg(c, x, 3); }   // left first
        else if (n48cn_isfma(c, x)) { if (*n >= N48CN_MAXLEAVES || sp + 1 > N48CN_MAXLEAVES) return 0; out[(*n)++] = N48CN_LF(1, 0, x); stack[sp++] = n48cn_arg(c, x, 7); }
        else if (n48cn_isdot(c, x)) { const uint32_t wd = n48cn_tw(c, n48cn_arg(c, x, 3)); if (*n + wd > N48CN_MAXLEAVES) return 0; for (uint32_t j = 0; j < wd; j++) out[(*n)++] = N48CN_LF(2, j, x); }
        else { if (*n >= N48CN_MAXLEAVES) return 0; out[(*n)++] = x; }
    }
    return 1;
}
// The word of an image read (OpImageSampleExplicitLod, OpImageFetch) that is a mask of image operands (a literal, not an id); 0 = none.
static inline uint32_t n48cn_imgmask(uint32_t op) { return op == 88u || op == 95u ? 5u : 0u; }
static uint64_t n48cn_hs(n48cn_t *c, uint32_t id) {
    if (id >= c->bound || !c->def[id]) return n48cn_tag("?");
    if (c->hsst[id] == 2) return c->hs[id];
    if (++c->depth > N48CN_MAXDEPTH) { c->fail = 1; c->depth--; return 0; }
    const uint32_t op = n48cn_op(c, id), len = n48cn_len(c, id); uint64_t r;
    if (op == 21u || op == 22u) r = n48cn_mix(n48cn_mix(n48cn_tag("t"), op), n48cn_arg(c, id, 2));
    else if (op == 23u) r = n48cn_mix(n48cn_mix(n48cn_tag("tv"), n48cn_hs(c, n48cn_arg(c, id, 2))), n48cn_arg(c, id, 3));
    else if (op == 32u) r = n48cn_mix(n48cn_mix(n48cn_tag("ptr"), n48cn_arg(c, id, 2)), n48cn_hs(c, n48cn_arg(c, id, 3)));
    else if (op == 24u) r = n48cn_mix(n48cn_mix(n48cn_tag("mat"), n48cn_hs(c, n48cn_arg(c, id, 2))), n48cn_arg(c, id, 3));
    else if (op == 28u || op == 29u || op == 30u || op == 33u) { r = n48cn_mix(n48cn_tag("ty"), op); for (uint32_t k = 2; k < len; k++) r = n48cn_mix(r, n48cn_hs(c, n48cn_arg(c, id, k))); }
    else if (op >= 19u && op <= 33u) { r = n48cn_mix(n48cn_tag("ty"), op); for (uint32_t k = 2; k < len; k++) r = n48cn_mix(r, n48cn_arg(c, id, k)); }
    else if (op == 59u) r = n48cn_mix(n48cn_mix(n48cn_tag("var"), n48cn_arg(c, id, 3)), c->noloc && n48cn_arg(c, id, 3) == 1u ? c->dhn[id] : c->dh[id]);
    else if (op == 65u || op == 66u) { r = n48cn_mix(n48cn_tag("ac"), n48cn_hs(c, n48cn_arg(c, id, 3))); for (uint32_t k = 4; k < len; k++) r = n48cn_mix(r, n48cn_hc(c, n48cn_arg(c, id, k), 0)); }
    else { r = n48cn_tag("v"); const uint32_t n = n48cn_tw(c, id); for (uint32_t k = 0; k < n; k++) r = n48cn_mix(r, n48cn_hc(c, id, k)); }
    c->depth--; c->hs[id] = r; c->hsst[id] = 2; return r;
}
static inline uint32_t n48cn_k(const n48cn_t *c, uint32_t x, uint32_t k) { return n48cn_tw(c, x) > 1u ? k : 0u; }   // the component of an operand that belongs to component k of the result
static inline uint64_t n48cn_lh(n48cn_t *c, n48cn_leaf l, uint32_t k) {   // component k of a term
    const uint32_t x = (uint32_t)l, kind = (uint32_t)(l >> 32) & 3u, j = (uint32_t)(l >> 40) & 3u;
    if (kind == 1u) { const uint32_t a = n48cn_arg(c, x, 5), b = n48cn_arg(c, x, 6); uint64_t p[2] = { n48cn_hc(c, a, n48cn_k(c, a, k)), n48cn_hc(c, b, n48cn_k(c, b, k)) }; return n48cn_set(n48cn_tag("mul"), p, 2); }
    if (kind == 2u) { uint64_t p[2] = { n48cn_hc(c, n48cn_arg(c, x, 3), j), n48cn_hc(c, n48cn_arg(c, x, 4), j) }; return n48cn_set(n48cn_tag("mul"), p, 2); }
    return n48cn_hc(c, x, n48cn_k(c, x, k));
}
static uint64_t n48cn_hc(n48cn_t *c, uint32_t id, uint32_t k) {
    if (id >= c->bound || !c->def[id] || k > 3u) return n48cn_tag("?");
    const size_t key = (size_t)id * 4u + k;
    if (c->st[key] == 2) return c->hc[key];
    if (c->st[key] == 1) return n48cn_tag("cycle");
    if (++c->depth > N48CN_MAXDEPTH) { c->fail = 1; c->depth--; return 0; }
    c->st[key] = 1;
    const uint32_t op = n48cn_op(c, id), len = n48cn_len(c, id); uint64_t r;
    #define A(n) n48cn_arg(c, id, (n))
    if (op == 43u) { int nz = 0; for (uint32_t j = 3; j < len; j++) nz |= A(j) != 0u;
        if (!nz) r = n48cn_tag("zero"); else { r = n48cn_mix(n48cn_tag("c"), n48cn_hs(c, A(1))); for (uint32_t j = 3; j < len; j++) r = n48cn_mix(r, A(j)); } }
    else if (op == 44u) r = 3u + k < len ? n48cn_hc(c, A(3 + k), 0) : n48cn_tag("?");
    else if (op == 46u) r = n48cn_tag("zero");
    else if (op == 41u || op == 42u) r = n48cn_mix(n48cn_tag("bool"), op);
    else if (op == 1u) r = n48cn_tag("undef");
    else if (op == 61u) r = n48cn_mix(n48cn_mix(n48cn_tag("load"), n48cn_hs(c, A(3))), k);
    else if (op == 79u) { const uint32_t sel = 5u + k < len ? A(5 + k) : 0xffffffffu, n1 = n48cn_tw(c, A(3));
        r = sel == 0xffffffffu ? n48cn_tag("undef") : sel < n1 ? n48cn_hc(c, A(3), sel) : n48cn_hc(c, A(4), sel - n1); }
    else if (op == 80u) { r = n48cn_tag("?"); uint32_t acc = 0; for (uint32_t j = 3; j < len; j++) { const uint32_t n = n48cn_tw(c, A(j)); if (k < acc + n) { r = n48cn_hc(c, A(j), k - acc); break; } acc += n; } }
    else if (op == 81u) { if (len == 5u && n48cn_tw(c, A(3)) > 1u) r = n48cn_hc(c, A(3), A(4));
        else { r = n48cn_mix(n48cn_tag("ex"), n48cn_hs(c, A(3))); for (uint32_t j = 4; j < len; j++) r = n48cn_mix(r, A(j)); r = n48cn_mix(r, k); } }
    else if (op == 82u) { if (len == 6u) r = A(5) == k ? n48cn_hc(c, A(3), 0) : n48cn_hc(c, A(4), k); else r = n48cn_mix(n48cn_tag("ins"), k); }
    else if (n48cn_issum(c, id)) { size_t n = 0; uint64_t *sc = (uint64_t *)malloc(N48CN_MAXLEAVES * 16u);   // on the heap: this function recurses deeply
        if (!sc || !n48cn_flat(c, id, sc, &n)) { c->fail = 1; r = 0; } else { uint64_t *hv = sc + N48CN_MAXLEAVES; for (size_t j = 0; j < n; j++) hv[j] = n48cn_lh(c, sc[j], k); r = n48cn_set(n48cn_tag("sum"), hv, n); }
        free(sc); }
    else if (op == 133u) { uint64_t p[2] = { n48cn_hc(c, A(3), n48cn_k(c, A(3), k)), n48cn_hc(c, A(4), n48cn_k(c, A(4), k)) }; r = n48cn_set(n48cn_tag("mul"), p, 2); }
    else if (op == 142u) { uint64_t p[2] = { n48cn_hc(c, A(3), k), n48cn_hc(c, A(4), 0) }; r = n48cn_set(n48cn_tag("mul"), p, 2); }
    else if (op == 148u) { uint64_t hv[4]; const uint32_t n = n48cn_tw(c, A(3));
        for (uint32_t j = 0; j < n && j < 4u; j++) { uint64_t p[2] = { n48cn_hc(c, A(3), j), n48cn_hc(c, A(4), j) }; hv[j] = n48cn_set(n48cn_tag("mul"), p, 2); }
        r = n48cn_set(n48cn_tag("sum"), hv, n < 4u ? n : 4u); }
    else if (op == 12u) { r = n48cn_mix(n48cn_tag("ext"), len > 4u ? A(4) : 0u); for (uint32_t j = 5; j < len; j++) r = n48cn_mix(r, n48cn_hc(c, A(j), n48cn_k(c, A(j), k))); }
    else if (op == 245u) { uint64_t hv[N48CN_MAXLEAVES]; size_t n = 0; int same = 1;
        for (uint32_t j = 3; j + 1 < len && n < N48CN_MAXLEAVES; j += 2) { hv[n] = n48cn_hc(c, A(j), k); if (n && hv[n] != hv[0]) same = 0; n++; }
        r = n == 0 ? n48cn_tag("?") : same ? hv[0] : n48cn_set(n48cn_tag("phi"), hv, n); }   // a merge of the same value on every path is that value
    else if (op == 169u && len == 6u) r = n48cn_mix(n48cn_mix(n48cn_mix(n48cn_tag("sel"), n48cn_hc(c, A(3), n48cn_k(c, A(3), k))), n48cn_hc(c, A(4), k)), n48cn_hc(c, A(5), k));
    else if (op == 55u) r = n48cn_mix(n48cn_tag("param"), n48cn_hs(c, A(1)));
    else if (op == 83u && len == 4u) r = n48cn_hc(c, A(3), k);   // OpCopyObject: the value itself
    else if (op >= 109u && op <= 215u && len >= 4u) {   // conversions, arithmetic, comparisons, logic, bit operations: element-wise
        uint64_t hv[8]; size_t n = 0;
        for (uint32_t j = 3; j < len && n < 8u; j++) hv[n++] = n48cn_hc(c, A(j), n48cn_k(c, A(j), k));
        const int comm = op == 128u || op == 132u || (op >= 197u && op <= 199u) || (op >= 164u && op <= 167u) || op == 170u || op == 171u || op == 180u || op == 182u;
        if (comm) r = n48cn_set(n48cn_mix(n48cn_tag("op"), op), hv, n); else { r = n48cn_mix(n48cn_tag("op"), op); for (size_t j = 0; j < n; j++) r = n48cn_mix(r, hv[j]); }
    }
    else { c->fail = 1; r = 0; }   // an instruction this pass does not know: leave the module alone
    #undef A
    c->depth--; c->hc[key] = r; c->st[key] = 2; return r;
}

typedef struct { uint32_t *w; size_t n, cap; int oom; } n48cn_buf;
static inline void n48cn_put(n48cn_buf *b, const uint32_t *w, size_t n) {
    if (b->oom) return;
    if (b->n + n > b->cap) { size_t nc = (b->cap + n) * 2u; uint32_t *nw = (uint32_t *)realloc(b->w, nc * 4u); if (!nw) { b->oom = 1; return; } b->w = nw; b->cap = nc; }
    memcpy(b->w + b->n, w, n * 4u); b->n += n;
}
static inline void n48cn_ins5(n48cn_buf *b, uint32_t op, uint32_t a, uint32_t r, uint32_t x, uint32_t y) { const uint32_t i[5] = { (5u << 16) | op, a, r, x, y }; n48cn_put(b, i, 5); }

// Returns a malloc'd rewritten copy of the module (*outw = its length in words), or NULL when there is nothing to do or the module is not
// understood. counts[0] / counts[1] (optional): sums / dot products rewritten; hash[4] (optional): the position's per-component hash.
// strict: 0 = one order; 1 = one order, and the arithmetic of the position gets NoContraction; 2 = the order the application wrote, with every
// fused multiply-add and dot product taken apart into products and a left-to-right sum, and NoContraction. The one order comes from a hash that names buffers by their binding number, so it needs a mesh's functions to bind the same
// buffer at the same number. Shadow of the Tomb Raider does not: of its 94 sets of vertex functions with the very same position arithmetic, 43 (242
// functions, all kinds of skinned meshes among them) came out in DIFFERENT orders, and the colour pass (depth test: equal) left black pixels.
// Taking the fused multiply-adds apart is needed there too: the pre-pass of its skinned meshes adds the bone weights 5 to 8 with fma, the colour
// pass with separate products (Lara's clothes and the soldiers: small black patches with jagged edges).
static uint32_t *n48_spv_canon_position_mode(const uint32_t *w, size_t nw, size_t *outw, unsigned counts[2], uint64_t hash[4], int strict) {
    if (nw < 6 || w[0] != 0x07230203u) return NULL;
    const uint32_t bound = w[3];
    if (bound < 2u || bound > (1u << 22)) return NULL;
    n48cn_t c; memset(&c, 0, sizeof c); c.w = w; c.nw = nw; c.bound = bound;
    c.def = (uint32_t *)calloc(bound, 4); c.dh = (uint64_t *)calloc(bound, 8); c.dhn = (uint64_t *)calloc(bound, 8); int mok = 1;
    for (int m = 0; m < 2; m++) { c.memo[m].hc = (uint64_t *)calloc((size_t)bound * 4u, 8); c.memo[m].st = (uint8_t *)calloc((size_t)bound * 4u, 1); c.memo[m].hs = (uint64_t *)calloc(bound, 8); c.memo[m].hsst = (uint8_t *)calloc(bound, 1);
        mok &= c.memo[m].hc && c.memo[m].st && c.memo[m].hs && c.memo[m].hsst; }
    n48cn_mode(&c, 1); uint8_t *reach = (uint8_t *)calloc(bound, 1); uint32_t *stack = (uint32_t *)malloc((size_t)bound * 4u + 16u);
    uint32_t *vid = (uint32_t *)calloc(bound, 4);
    uint32_t *res = NULL; n48cn_buf ob; memset(&ob, 0, sizeof ob);
    if (!c.def || !c.dh || !c.dhn || !mok || !reach || !stack || !vid) goto done;
    uint32_t posvar = 0, f32 = 0, root = 0; int ok = 1;
    for (size_t i = 5; i < nw; ) {   // definitions, decorations, the store to Position
        const uint32_t op = w[i] & 0xffffu, n = w[i] >> 16;
        if (!n || i + n > nw) { ok = 0; break; }
        if (op == 11u && n >= 6 && w[i + 1] < bound && !memcmp(&w[i + 2], "GLSL.std.450", 13)) c.glsl = w[i + 1];
        else if (op == 71u && n >= 3 && w[i + 1] < bound) { uint64_t h = n48cn_tag("d"); for (uint32_t j = 2; j < n; j++) h = n48cn_mix(h, w[i + j]); c.dh[w[i + 1]] += h; if (w[i + 2] != 30u) c.dhn[w[i + 1]] += h;   // a sum: independent of the order of the decorations
            if (n >= 4 && w[i + 2] == 11u && w[i + 3] == 0u) posvar = w[i + 1]; }
        else if (op >= 19u && op <= 33u) { if (n >= 2 && w[i + 1] < bound) c.def[w[i + 1]] = (uint32_t)i; if (op == 22u && n >= 3 && w[i + 2] == 32u && !f32) f32 = w[i + 1]; }
        else if ((op == 1u || (op >= 41u && op <= 46u) || op == 55u || op == 57u || op == 59u || op == 61u || op == 65u || op == 66u || (op >= 79u && op <= 83u) || op == 12u || op == 245u || (op >= 86u && op <= 215u)) && n >= 3 && w[i + 2] < bound)
            c.def[w[i + 2]] = (uint32_t)i;
        else if (op == 62u && n >= 3 && posvar && w[i + 1] == posvar) root = w[i + 2];   // OpStore Position value (the last one wins)
        i += n;
    }
    if (!ok || !posvar || !root || !f32 || root >= bound) goto done;
    c.f32 = f32;
    for (int guard = 0; guard < 8; guard++) {   // look through "extract member i of (insert ... )" to the inserted value
        if (n48cn_op(&c, root) != 81u || n48cn_len(&c, root) != 5u || n48cn_tw(&c, n48cn_arg(&c, root, 3)) != 1u) break;
        uint32_t comp = n48cn_arg(&c, root, 3); const uint32_t idx = n48cn_arg(&c, root, 4); uint32_t found = 0;
        for (int g2 = 0; g2 < 64 && n48cn_op(&c, comp) == 82u; g2++) { if (n48cn_len(&c, comp) == 6u && n48cn_arg(&c, comp, 5) == idx) { found = n48cn_arg(&c, comp, 3); break; } comp = n48cn_arg(&c, comp, 4); }
        if (!found) break;
        root = found;
    }
    {   // everything the position depends on (stops at loads, constants, variables)
        size_t sp = 0; stack[sp++] = root;
        while (sp) {
            const uint32_t x = stack[--sp];
            if (x >= bound || !c.def[x] || reach[x]) continue;
            reach[x] = 1; const uint32_t op = n48cn_op(&c, x), n = n48cn_len(&c, x);
            if (op == 61u || op == 59u || op == 1u || (op >= 41u && op <= 46u) || (op >= 19u && op <= 33u)) continue;
            uint32_t a = 3, b = n, step = 1;
            if (op == 79u || op == 82u) b = 5; else if (op == 81u) b = 4; else if (op == 12u) a = 5; else if (op == 245u) step = 2;
            for (uint32_t j = a; j < b && j < n; j += step) { if (j == n48cn_imgmask(op)) continue; if (sp >= (size_t)bound) break; stack[sp++] = c.w[c.def[x] + j]; }
        }
    }
    const int keep = strict == 2;   // the order stays as written, so nothing has to be known about where a term comes from
    const uint32_t nroot = n48cn_tw(&c, root);
    if (!keep) {
        for (uint32_t k = 0; k < nroot; k++) { const uint64_t h = n48cn_hc(&c, root, k); if (hash) hash[k] = h; }   // the location-independent hash
        if (c.fail) goto done;
        n48cn_mode(&c, 0); for (uint32_t k = 0; k < nroot; k++) (void)n48cn_hc(&c, root, k);
        if (c.fail) goto done;
    }
    uint32_t nb = bound; unsigned nsum = 0, ndot = 0;
    for (uint32_t x = 1; x < bound; x++) {   // the ids of the products that Fma and dot products get (vid[x]: the product, or 3 ids per component)
        if (!reach[x]) continue;
        if (n48cn_isfma(&c, x)) vid[x] = nb++; else if (n48cn_isdot(&c, x)) { vid[x] = nb; nb += 3u * n48cn_tw(&c, n48cn_arg(&c, x, 3)); }
    }
    n48cn_put(&ob, w, 5);
    for (size_t i = 5; i < nw; ) {
        const uint32_t op = w[i] & 0xffffu, n = w[i] >> 16;
        if (keep && (op == 12u || op == 148u) && n >= 5 && w[i + 2] < bound && vid[w[i + 2]]) {
            const uint32_t id = w[i + 2], ty = w[i + 1], v = vid[id];
            if (op == 12u) { n48cn_ins5(&ob, 133u, ty, v, w[i + 5], w[i + 6]); n48cn_ins5(&ob, 129u, ty, id, v, w[i + 7]); nsum++; }
            else {
                const uint32_t dw = n48cn_tw(&c, w[i + 3]); uint32_t acc = 0;
                for (uint32_t j = 0; j < dw; j++) { const uint32_t ea = v + 3u * j, eb = ea + 1u, mm = ea + 2u;
                    n48cn_ins5(&ob, 81u, f32, ea, w[i + 3], j); n48cn_ins5(&ob, 81u, f32, eb, w[i + 4], j); n48cn_ins5(&ob, 133u, f32, mm, ea, eb);
                    if (!j) acc = mm; else { const uint32_t rid = j == dw - 1u ? id : nb++; n48cn_ins5(&ob, 129u, f32, rid, acc, mm); acc = rid; } }
                ndot++;
            }
            i += n; continue;
        }
        if (!keep && (op == 129u || op == 12u || op == 148u) && n >= 5 && w[i + 2] < bound && reach[w[i + 2]] && n48cn_issum(&c, w[i + 2])) {
            const uint32_t id = w[i + 2], ty = w[i + 1], wd = n48cn_tw(&c, id); n48cn_leaf lv[N48CN_MAXLEAVES]; uint64_t key[N48CN_MAXLEAVES], key2[N48CN_MAXLEAVES]; size_t m = 0;
            if (op == 12u) n48cn_ins5(&ob, 133u, ty, vid[id], w[i + 5], w[i + 6]);   // the product of an Fma, on its own
            else if (op == 148u) { const uint32_t dw = n48cn_tw(&c, w[i + 3]);
                for (uint32_t j = 0; j < dw; j++) { const uint32_t ea = vid[id] + 3u * j, eb = ea + 1u, mm = ea + 2u;
                    n48cn_ins5(&ob, 81u, f32, ea, w[i + 3], j); n48cn_ins5(&ob, 81u, f32, eb, w[i + 4], j); n48cn_ins5(&ob, 133u, f32, mm, ea, eb); } }
            if (!n48cn_flat(&c, id, lv, &m) || m < 2) { c.fail = 1; break; }
            for (int md = 1; md >= 0; md--) { n48cn_mode(&c, md); uint64_t *kk = md ? key : key2;
                for (size_t j = 0; j < m; j++) { uint64_t h = n48cn_tag("v"); for (uint32_t k = 0; k < wd; k++) h = n48cn_mix(h, n48cn_lh(&c, lv[j], k)); kk[j] = h; } }
            for (size_t a = 1; a < m; a++) { const n48cn_leaf v = lv[a]; const uint64_t kv = key[a], k2 = key2[a]; size_t j = a;   // stable
                while (j && (key[j - 1] > kv || (key[j - 1] == kv && key2[j - 1] > k2))) { lv[j] = lv[j - 1]; key[j] = key[j - 1]; key2[j] = key2[j - 1]; j--; }
                lv[j] = v; key[j] = kv; key2[j] = k2; }
            #define N48CN_LID(l) (((uint32_t)((l) >> 32) & 3u) == 1u ? vid[(uint32_t)(l)] : ((uint32_t)((l) >> 32) & 3u) == 2u ? vid[(uint32_t)(l)] + 3u * ((uint32_t)((l) >> 40) & 3u) + 2u : (uint32_t)(l))
            uint32_t acc = N48CN_LID(lv[0]);
            for (size_t j = 1; j < m; j++) { const uint32_t rid = j == m - 1 ? id : nb++; n48cn_ins5(&ob, 129u, ty, rid, acc, N48CN_LID(lv[j])); acc = rid; }
            #undef N48CN_LID
            if (op == 148u) ndot++; else nsum++;
            i += n; continue;
        }
        n48cn_put(&ob, w + i, n); i += n;
    }
    if (c.fail || ob.oom || (!keep && !nsum && !ndot)) goto done;
    unsigned ntag = 0;
    // Keep the split products and ordered sums separate in depth and colour passes.
    // Only touch position dependencies and arithmetic emitted by this pass.
    if (strict) {
        uint8_t *skip = calloc(nb, 1);
        if (!skip) goto done;
        size_t at = 0;
        n48cn_buf tags = {0};
        for (size_t i = 5; i < ob.n; i += ob.w[i] >> 16) {
            uint32_t op = ob.w[i] & 65535u, len = ob.w[i] >> 16;
            if (!at && op >= 19 && op <= 39) at = i;
            if (op == 71 && len >= 3 && ob.w[i+1] < nb &&
                (ob.w[i+2] == 42 || ob.w[i+2] == 40)) skip[ob.w[i+1]] = 1;
            if (len != 5 || (op != 129 && op != 131 && op != 133 && op != 142 && !(keep && (op == 136 || op == 148)))) continue;
            uint32_t id = ob.w[i+2];
            if (id >= nb || skip[id] || (id < bound && !reach[id])) continue;
            const uint32_t tag[] = { (3u << 16) | 71u, id, 42u }; // NoContraction
            n48cn_put(&tags, tag, 3); ntag++;
        }
        free(skip);
        if (!at || tags.oom) { free(tags.w); goto done; }
        if (tags.n) {
            n48cn_buf decorated = {0};
            n48cn_put(&decorated, ob.w, at);
            n48cn_put(&decorated, tags.w, tags.n);
            n48cn_put(&decorated, ob.w + at, ob.n - at);
            free(ob.w); ob = decorated;
        }
        free(tags.w);
        if (ob.oom || (keep && !ntag)) goto done;   // nothing to decorate: the module as it is
    }
    ob.w[3] = nb; res = ob.w; ob.w = NULL; *outw = ob.n;
    if (counts) { counts[0] = nsum; counts[1] = ndot; }
done:
    free(c.def); free(c.dh); free(c.dhn); for (int m = 0; m < 2; m++) { free(c.memo[m].hc); free(c.memo[m].st); free(c.memo[m].hs); free(c.memo[m].hsst); } free(reach); free(stack); free(vid); free(ob.w);
    return res;
}
static inline uint32_t *n48_spv_canon_position(const uint32_t *w, size_t nw, size_t *outw, unsigned counts[2], uint64_t hash[4]) {
    return n48_spv_canon_position_mode(w,nw,outw,counts,hash,0);
}
#endif
