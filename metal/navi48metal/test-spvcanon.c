// Host test of n48_spvcanon.h: the arithmetic of a vertex position in the functions of one mesh.
// Two functions with the very same sum, whose buffers have different binding numbers (as in Shadow of the Tomb Raider):
//   mode 0 (every other application) may order the two sums differently, because its order comes from a hash with the binding number in it;
//   mode 2 (that game) keeps the order as written, takes fused multiply-adds and dot products apart and adds NoContraction to the arithmetic
//   the position depends on. The same sum written with fma, with separate products or as a dot product must come out as the same operations.
//   cc -std=c11 -Wall -Wextra -Werror -O2 test-spvcanon.c -o /tmp/test-spvcanon && /tmp/test-spvcanon
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "n48_spvcanon.h"
static int bad, checks;
#define CHECK(c, m) do { checks++; if (!(c)) { printf("FAIL %s (line %d)\n", m, __LINE__); bad++; } } while (0)
typedef struct { uint32_t w[512]; size_t n; } mod;
static void op(mod *m, uint32_t code, unsigned n, const uint32_t *a) { m->w[m->n++] = ((n + 1u) << 16) | code; for (unsigned i = 0; i < n; i++) m->w[m->n++] = a[i]; }
#define OP(m, code, ...) do { const uint32_t a_[] = { __VA_ARGS__ }; op(m, code, sizeof a_ / 4u, a_); } while (0)
enum { MAIN = 1, POS, VOID, FN, F32, V4, POUT, PUNI, A, B, C, D, LAB, LA, LB, LC, LD, S1, S2, S3, OTHER, BOUND };
// position = ((A + B) + C) * D;  OTHER = A + D is not part of it
static mod make(const uint32_t bind[4]) {
    mod m = { { 0x07230203u, 0x00010400u, 0, BOUND, 0 }, 5 };
    OP(&m, 17, 1);
    OP(&m, 14, 0, 1);
    OP(&m, 15, 0, MAIN, 0x6e69616du, 0, POS);
    OP(&m, 71, POS, 11, 0);
    for (uint32_t i = 0; i < 4; i++) { OP(&m, 71, A + i, 34, 0); OP(&m, 71, A + i, 33, bind[i]); }
    OP(&m, 19, VOID); OP(&m, 33, FN, VOID); OP(&m, 22, F32, 32); OP(&m, 23, V4, F32, 4); OP(&m, 32, POUT, 3, V4); OP(&m, 32, PUNI, 2, V4);
    OP(&m, 59, POUT, POS, 3); for (uint32_t i = 0; i < 4; i++) OP(&m, 59, PUNI, A + i, 2);
    OP(&m, 54, VOID, MAIN, 0, FN); OP(&m, 248, LAB);
    for (uint32_t i = 0; i < 4; i++) OP(&m, 61, V4, LA + i, A + i);
    OP(&m, 129, V4, OTHER, LA, LD);
    OP(&m, 129, V4, S1, LA, LB); OP(&m, 129, V4, S2, S1, LC); OP(&m, 133, V4, S3, S2, LD);
    OP(&m, 62, POS, S3); m.w[m.n++] = (1u << 16) | 253u; m.w[m.n++] = (1u << 16) | 56u;
    return m;
}
static int tagged(const uint32_t *w, size_t n, uint32_t id) { for (size_t i = 5; i < n; i += w[i] >> 16) if (w[i] == ((3u << 16) | 71u) && w[i + 1] == id && w[i + 2] == 42u) return 1; return 0; }
// the module without its NoContraction decorations
static size_t strip(const uint32_t *w, size_t n, uint32_t *o) { size_t k = 5; memcpy(o, w, 20); for (size_t i = 5; i < n; i += w[i] >> 16) { if (w[i] == ((3u << 16) | 71u) && w[i + 2] == 42u) continue; memcpy(o + k, w + i, (w[i] >> 16) * 4u); k += w[i] >> 16; } return k; }
// the buffers (0..3 = A..D) a sum adds, in the order it adds them; follows nested sums left to right
static unsigned order(const uint32_t *w, size_t n, uint32_t id, unsigned *o, unsigned k) {
    if (id >= LA && id <= LD) { o[k++] = id - LA; return k; }
    for (size_t i = 5; i < n; i += w[i] >> 16) if ((w[i] & 65535u) == 129u && w[i + 2] == id) { k = order(w, n, w[i + 3], o, k); return order(w, n, w[i + 4], o, k); }
    return k;
}
// position.x = (base + A.x * B.x) + A.y * B.y in three spellings: how = 0 fused, 1 separate products, 2 (base = 0) a dot product, 3 its explicit sum
enum { GLSL = BOUND, U32, X0, Y0, X1, Y1, BASE, P0, P1, T0, T1, OUT, BOUND2, V2 = LD, PU2 = LC };
static mod skin(int how) {
    mod m = { { 0x07230203u, 0x00010400u, 0, BOUND2, 0 }, 5 };
    OP(&m, 17, 1); OP(&m, 11, GLSL, 0x4c534c47u, 0x6474732eu, 0x3035342eu, 0u);
    OP(&m, 14, 0, 1); OP(&m, 15, 0, MAIN, 0x6e69616du, 0, POS); OP(&m, 71, POS, 11, 0);
    for (uint32_t i = 0; i < 3; i++) { OP(&m, 71, A + i, 34, 0); OP(&m, 71, A + i, 33, i); }
    OP(&m, 19, VOID); OP(&m, 33, FN, VOID); OP(&m, 22, F32, 32); OP(&m, 23, V2, F32, 2); OP(&m, 23, V4, F32, 4); OP(&m, 32, POUT, 3, V4); OP(&m, 32, PUNI, 2, V4); OP(&m, 32, PU2, 2, V2);
    OP(&m, 59, POUT, POS, 3); OP(&m, 59, PU2, A, 2); OP(&m, 59, PU2, B, 2); OP(&m, 59, PUNI, C, 2);
    OP(&m, 54, VOID, MAIN, 0, FN); OP(&m, 248, LAB); OP(&m, 61, V2, LA, A); OP(&m, 61, V2, LB, B); OP(&m, 61, V4, OTHER, C); OP(&m, 81, F32, BASE, OTHER, 0);
    OP(&m, 81, F32, X0, LA, 0); OP(&m, 81, F32, Y0, LB, 0); OP(&m, 81, F32, X1, LA, 1); OP(&m, 81, F32, Y1, LB, 1);
    if (how == 0) { OP(&m, 12, F32, T0, GLSL, 50, X0, Y0, BASE); OP(&m, 12, F32, T1, GLSL, 50, X1, Y1, T0); }
    else if (how == 1) { OP(&m, 133, F32, P0, X0, Y0); OP(&m, 129, F32, T0, P0, BASE); OP(&m, 133, F32, P1, X1, Y1); OP(&m, 129, F32, T1, P1, T0); }
    else if (how == 2) OP(&m, 148, F32, T1, LA, LB);
    else { OP(&m, 133, F32, P0, X0, Y0); OP(&m, 133, F32, P1, X1, Y1); OP(&m, 129, F32, T1, P0, P1); }
    OP(&m, 80, V4, OUT, T1, T1, T1, T1); OP(&m, 62, POS, OUT); m.w[m.n++] = (1u << 16) | 253u; m.w[m.n++] = (1u << 16) | 56u;
    return m;
}
// the value of an id as text: only what is computed, in which order (the names of the ids do not matter)
static const uint32_t *def(const uint32_t *w, size_t n, uint32_t id) { for (size_t i = 5; i < n; i += w[i] >> 16) { const uint32_t o = w[i] & 65535u; if ((o == 12u || o == 61u || (o >= 80u && o <= 82u) || (o >= 129u && o <= 148u)) && w[i + 2] == id) return w + i; } return NULL; }
static void text(const uint32_t *w, size_t n, uint32_t id, char *o, size_t cap) {
    const uint32_t *d = def(w, n, id); const size_t u = strlen(o); if (!d || u + 40 > cap) return;
    const uint32_t k = d[0] & 65535u;
    if (k == 61u) snprintf(o + u, cap - u, "[%u]", d[3]);
    else if (k == 81u) { text(w, n, d[3], o, cap); snprintf(o + strlen(o), cap - strlen(o), ".%u", d[4]); }
    else if (k == 12u) { strcat(o, "fma("); text(w, n, d[5], o, cap); strcat(o, ","); text(w, n, d[6], o, cap); strcat(o, ","); text(w, n, d[7], o, cap); strcat(o, ")"); }
    else if (k == 129u || k == 133u) { strcat(o, "("); text(w, n, d[3], o, cap); strcat(o, k == 129u ? " + " : " * "); text(w, n, d[4], o, cap); strcat(o, ")"); }
    else strcat(o, k == 148u ? "dot" : "?");
}
static void spellings(void) {
    char t[4][512]; memset(t, 0, sizeof t);
    for (int how = 0; how < 4; how++) {
        const mod m = skin(how); size_t nw = 0; unsigned cnt[2] = { 0, 0 }; uint32_t *o = n48_spv_canon_position_mode(m.w, m.n, &nw, cnt, NULL, 2); CHECK(o != NULL, "mode 2 takes every spelling"); if (!o) continue;
        text(o, nw, T1, t[how], sizeof t[how]); int all = 1;
        for (size_t i = 5; i < nw; i += o[i] >> 16) { const uint32_t k = o[i] & 65535u; if (k == 129u || k == 133u) all &= tagged(o, nw, o[i + 2]); CHECK(!(k == 12u || k == 148u), "no fused multiply-add and no dot product is left"); }
        CHECK(all, "the new products and sums are marked as well"); CHECK(cnt[0] == (how ? 0u : 2u) && cnt[1] == (how == 2), "counted"); CHECK(o[3] > BOUND2 || how == 1 || how == 3, "new ids stay below the new bound");
        free(o);
    }
    CHECK(t[0][0] && !strcmp(t[0], t[1]), "fma and separate products: the same operations in the same order"); CHECK(t[2][0] && !strcmp(t[2], t[3]), "a dot product and its sum: the same operations in the same order");
    if (strcmp(t[0], t[1]) || strcmp(t[2], t[3])) printf("  %s\n  %s\n  %s\n  %s\n", t[0], t[1], t[2], t[3]);
}
int main(void) {
    spellings();
    static const uint32_t binds[][4] = { { 5, 7, 9, 6 }, { 5, 7, 10, 6 }, { 6, 8, 10, 5 }, { 9, 5, 7, 6 }, { 1, 2, 3, 4 }, { 12, 3, 8, 0 } };
    const unsigned N = sizeof binds / sizeof binds[0]; unsigned first[8] = { 0 }, differ = 0;
    for (unsigned i = 0; i < N; i++) {
        const mod m = make(binds[i]); size_t nw = 0; unsigned cnt[2];
        uint32_t *o = n48_spv_canon_position_mode(m.w, m.n, &nw, cnt, NULL, 2); CHECK(o != NULL, "mode 2 decorates");
        if (o) {
            uint32_t s[512]; const size_t k = nw <= 512 ? strip(o, nw, s) : 0;
            CHECK(k == m.n && !memcmp(s, m.w, k * 4u), "mode 2: without the decorations it is the module as written");
            CHECK(tagged(o, nw, S1) && tagged(o, nw, S2) && tagged(o, nw, S3), "every sum and product of the position is marked");
            CHECK(!tagged(o, nw, OTHER), "arithmetic the position does not depend on is left alone");
            unsigned q[8]; CHECK(order(o, nw, S2, q, 0) == 3 && q[0] == 0 && q[1] == 1 && q[2] == 2, "A + B + C, whatever the binding numbers");
            free(o);
        }
        o = n48_spv_canon_position_mode(m.w, m.n, &nw, cnt, NULL, 0); CHECK(o != NULL && cnt[0] > 0, "mode 0 puts the sum into its own order");
        if (o) {
            CHECK(!tagged(o, nw, S1) && !tagged(o, nw, S2), "mode 0 adds no decoration");
            unsigned q[8] = { 0 }; CHECK(order(o, nw, S2, q, 0) == 3, "still the same three terms"); if (!i) memcpy(first, q, sizeof q); else differ += memcmp(first, q, 3 * sizeof *q) != 0;
            uint32_t *again = NULL; size_t n2 = 0; const mod same = make(binds[i]); again = n48_spv_canon_position_mode(same.w, same.n, &n2, cnt, NULL, 0);
            CHECK(again && n2 == nw && !memcmp(o, again, nw * 4u), "mode 0: the same numbers give the same order"); free(again); free(o);
        }
    }
    CHECK(differ > 0, "why mode 2 exists: with other binding numbers mode 0 can choose another order for the same sum");
    size_t nw = 0; unsigned cnt[2]; mod m = make(binds[0]);
    CHECK(!n48_spv_canon_position_mode(m.w, 5, &nw, cnt, NULL, 2) && !n48_spv_canon_position_mode(m.w, m.n - 3, &nw, cnt, NULL, 2), "a module without a position or cut short is left alone");
    printf("test-spvcanon: %d checks, %d failed\n", checks, bad); return bad != 0;
}
