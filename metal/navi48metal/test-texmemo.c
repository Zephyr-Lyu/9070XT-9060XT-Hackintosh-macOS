// Host unit test of n48_texmemo.h: a draw may skip the visit of a bound texture only when that visit would have done nothing.
//   cc -O1 -Wall -Wextra -Werror -o /tmp/test-texmemo test-texmemo.c && /tmp/test-texmemo
#include "n48_texmemo.h"
#include <stdio.h>
#include <string.h>
#include "n48_test_source.h"

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)
static uint64_t seed = 0x9E3779B97F4A7C15ull;
static unsigned rnd(unsigned n) { seed ^= seed << 13; seed ^= seed >> 7; seed ^= seed << 17; return (unsigned)((seed >> 11) % n); }

// A model of the encoder's rule. plain: only the layout matters. Not plain: the visit has other effects, so it is never skipped.
typedef struct model_tex { unsigned layout, want; int plain; struct model_tex *root; uint64_t view, visits; } model_tex;
static model_tex *base(model_tex *t) { return t->root ? t->root : t; }
static int visit(model_tex *t) {   // what n48NeedTex:layout: does; returns 1 when it had any effect
    t->visits++; if (!t->plain) return 1;
    model_tex *b = base(t); if (b->layout == t->want) return 0;
    b->layout = t->want; return 1;
}

int main(int argc, char **argv) {
    n48tm_ent e; memset(&e, 0, sizeof e);
    int a = 0, b = 0; unsigned lay = 5;
    // an entry that was never filled matches nothing, not even no texture
    CHECK(!n48tm_known(&e, NULL)); CHECK(!n48tm_current(&e, NULL)); CHECK(!n48tm_known(&e, &a)); CHECK(!n48tm_current(&e, &a));
    n48tm_note(&e, &a, &lay, 5, 77);
    CHECK(n48tm_known(&e, &a) && e.view == 77); CHECK(n48tm_current(&e, &a));
    CHECK(!n48tm_known(&e, &b)); CHECK(!n48tm_current(&e, &b)); CHECK(!n48tm_current(&e, NULL));
    lay = 2; CHECK(!n48tm_current(&e, &a)); CHECK(n48tm_known(&e, &a));   // moved by someone else: the next draw visits it
    lay = 5; CHECK(n48tm_current(&e, &a));
    n48tm_note(&e, &a, NULL, 0, 78); CHECK(n48tm_known(&e, &a) && e.view == 78); CHECK(!n48tm_current(&e, &a));   // not plain: never skipped

    // random use: the layouts after every draw are those of the rule without the memo, and nothing with an effect is skipped
    enum { NT = 24, SL = 8, STEPS = 400000 };
    static model_tex x[NT], y[NT]; static n48tm_ent m[SL]; int slot[SL]; uint64_t skipped = 0;
    for (int i = 0; i < NT; i++) {
        x[i] = (model_tex){ .layout = rnd(4), .want = i % 5 == 4 ? 1u : 3u, .plain = i % 6 != 5, .view = 1000u + (uint64_t)i };
        if (i >= 16) { x[i].root = &x[i - 16]; x[i].plain = x[i - 16].plain; x[i].want = x[i - 16].want; }
        y[i] = x[i]; if (y[i].root) y[i].root = &y[i - 16];
    }
    for (int s = 0; s < SL; s++) slot[s] = -1;
    for (int n = 0; n < STEPS; n++) {
        const unsigned op = rnd(10);
        if (op == 0) slot[rnd(SL)] = (int)rnd(NT + 1) - 1;
        else if (op == 1) { const unsigned t = rnd(NT), l = rnd(4); base(&x[t])->layout = l; base(&y[t])->layout = l; }
        else for (int s = 0; s < SL; s++) if (slot[s] >= 0) {
            model_tex *p = &x[slot[s]], *q = &y[slot[s]]; visit(p);
            if (n48tm_current(&m[s], q)) { model_tex probe = *q; probe.root = NULL; probe.layout = base(q)->layout; CHECK(!visit(&probe)); skipped++; }
            else { if (!n48tm_known(&m[s], q)) n48tm_note(&m[s], q, q->plain ? &base(q)->layout : NULL, q->want, q->view); visit(q); }
            CHECK(m[s].view == q->view);
        }
        for (int i = 0; i < NT; i++) if (x[i].layout != y[i].layout) { CHECK(!"the layouts differ"); n = STEPS; break; }
    }
    for (int i = 0; i < NT; i++) if (!x[i].plain) CHECK(x[i].visits == y[i].visits);
    CHECK(skipped > STEPS);

    // how the bundle uses it
    char *src = n48_bundle_source(argc > 1 ? argv[1] : "."); CHECK(src);
    if (src) {
        CHECK(strstr(src, "_tmOn = _dcOn && N48DO.texMemo;"));
        CHECK(strstr(src, "if (_tmOn && !_gl92Draw && !pb[i].embedded.kind && ix < N48TM_SLOTS)"));
        CHECK(strstr(src, "if (_ios || _hostBuf || _disp || _hpHeap) return NULL;\n    if (_root) return [_root n48PlainSampleLayout:want];"));
        CHECK(strstr(src, "N48DO.texMemo = !n48_is_ws() && access(\"/private/tmp/n48m-notexmemo\", F_OK) != 0;"));
    }
    free(src);
    printf("%s: %d checks, %d failed (%llu visits skipped)\n", fails ? "FAIL" : "ok", checks, fails, (unsigned long long)skipped);
    return fails != 0;
}
