// test-intfmt.c: host test of n48_intfmt.h (bundle 19, missing menus: RG16Uint) plus source pins on the bundle sources that prove REACHABILITY and ORDER of the glue, not just the text.
// Build/run (from this directory):  cc -O1 -Wall -Wextra -Werror -o /tmp/test-intfmt test-intfmt.c && /tmp/test-intfmt .      (argv[1] = the directory holding the bundle sources, default ".")
// The clear table below is what Apple's Metal did on the M4 (test-intclear-semantics.m repeats it live against the real Metal and against this header).
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <math.h>
#include "n48_intfmt.h"
#include "n48_intfmt2.h"   // the channel widths kept in the format flags (the clear site reads them)
#include "n48_test_source.h"
static int fails;
#define CHECK(name, cond, ...) do { int ok_ = (cond); printf("%s %s: ", ok_ ? "ok  " : "FAIL", name); printf(__VA_ARGS__); printf("\n"); if (!ok_) fails++; } while (0)

static char *slurp(const char *dir, const char *name) {
    char p[1024]; snprintf(p, sizeof p, "%s/%s", dir, name); FILE *f = fopen(p, "rb"); if (!f) return NULL;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET); char *b = calloc(1, (size_t)n + 1); if (fread(b, 1, (size_t)n, f) != (size_t)n) { fclose(f); free(b); return NULL; } fclose(f); return b; }
static int count(const char *hay, const char *needle) { int n = 0; for (const char *p = hay; (p = strstr(p, needle)); p += strlen(needle)) n++; return n; }
static const char *at(const char *hay, const char *needle) { return strstr(hay, needle); }
// 1 when `needle` stands somewhere in [from, to)
static int between(const char *from, const char *to, const char *needle) { const char *p = strstr(from, needle); return p && p < to; }

int main(int argc, char **argv) {
    const char *dir = argc > 1 ? argv[1] : ".";
    // ---- the measured Metal clear conversion (RG16Uint, clearColor doubles) ----
    static const struct { double a, b; unsigned ea, eb; } m[] = {
        { 12345, 65535, 12345, 65535 }, { 0, 1, 0, 1 }, { 1.4, 1.5, 1, 1 }, { 2.5, 3.5, 2, 3 }, { 0.5, -1, 0, 0 }, { -5, 70000, 0, 65535 }, { 65536, 65535.5, 65535, 65535 },
        { 1e10, -1e10, 65535, 0 }, { 255.9999, 0.4999, 255, 0 }, { 4294967295.0, 1e300, 65535, 65535 }, { NAN, 1, 0, 1 },
    };
    int bad = 0; for (size_t i = 0; i < sizeof m / sizeof *m; i++) { unsigned a = n48if_clear_u(m[i].a, 16), b = n48if_clear_u(m[i].b, 16); if (a != m[i].ea || b != m[i].eb) { bad++; printf("   (%g, %g) -> (%u, %u) expected (%u, %u)\n", m[i].a, m[i].b, a, b, m[i].ea, m[i].eb); } }
    CHECK("clear conversion equals the 11 measured Metal rows", bad == 0, "%d rows differ", bad);
    CHECK("truncates, not rounds (1.5 -> 1, 2.5 -> 2, 3.5 -> 3, 255.9999 -> 255)", n48if_clear_u(1.5, 16) == 1 && n48if_clear_u(2.5, 16) == 2 && n48if_clear_u(3.5, 16) == 3 && n48if_clear_u(255.9999, 16) == 255, "ok");
    CHECK("saturates at 2^bits-1 (8, 16, 32 bits)", n48if_clear_u(1e9, 8) == 255 && n48if_clear_u(300, 8) == 255 && n48if_clear_u(65535.9, 16) == 65535 && n48if_clear_u(1e30, 32) == 0xFFFFFFFFu && n48if_clear_u(4294967295.0, 32) == 0xFFFFFFFFu, "ok");
    CHECK("negatives, -0 and NaN give 0", n48if_clear_u(-0.0, 16) == 0 && n48if_clear_u(-1e-9, 16) == 0 && n48if_clear_u(NAN, 16) == 0 && n48if_clear_u(-INFINITY, 16) == 0 && n48if_clear_u(INFINITY, 16) == 65535, "ok");
    CHECK("a float-bits clear would be wrong: (float)12345.0 reinterpreted as uint is not 12345", ({ float f = 12345.0f; uint32_t u; memcpy(&u, &f, 4); u != 12345u; }), "the bug the .uint32 rule prevents");
    // ---- the fallback write mask ----
    int ok = 1; for (unsigned wm = 0; wm < 16; wm++) { ok &= n48if_write_mask(1, 1, wm) == 0; ok &= n48if_write_mask(1, 0, wm) == wm; ok &= n48if_write_mask(0, 1, wm) == wm; ok &= n48if_write_mask(0, 0, wm) == wm; }
    CHECK("write mask: 0 only for (fallback AND integer attachment); every other case keeps the descriptor's mask", ok, "16 masks x 4 cases");

    // ---- source pins on the REAL bundle sources ----
    char *m_ = n48_bundle_source(dir); if (!m_) { printf("FAIL: cannot read the bundle sources in %s\n", dir); return 2; }
    CHECK("pin: flag bit 4u, distinct from N48F_A8 1u and N48F_DS 2u", count(m_, "#define N48F_UINT 4u") == 1 && count(m_, "#define N48F_A8 1u") == 1 && count(m_, "#define N48F_DS 2u") == 1, "one definition each");
    CHECK("pin: table entry RG16Uint -> VK_FORMAT_R16G16_UINT, 4 bytes, N48F_UINT (not 2u, not UNORM)", count(m_, "{ MTLPixelFormatRG16Uint,        VK_FORMAT_R16G16_UINT,              4, N48F_UINT }") == 1 && count(m_, "VK_FORMAT_R16G16_UINT,              4, N48F_UINT") == 1, "one entry (the vertex-format use of VK_FORMAT_R16G16_UINT is separate)");
    const char *tab = at(m_, "static const N48Fmt n48_fmts[] = {"), *tabend = tab ? at(tab, "\n};") : NULL, *ent = at(m_, "{ MTLPixelFormatRG16Uint,");
    CHECK("pin: the entry lies inside n48_fmts[] (the colour table), not the depth table", tab && tabend && ent && ent > tab && ent < tabend, "inside");
    CHECK("pin: kill file /private/tmp/n48m-nouint, one definition, one stat(), read through dispatch_once", count(m_, "#define N48_NOUINT_FILE \"/private/tmp/n48m-nouint\"") == 1 && count(m_, "stat(N48_NOUINT_FILE, &st)") == 1 && count(m_, "n48m-nouint\"") >= 1, "latched once per process");
    const char *nu = at(m_, "static BOOL n48_nouint(void) {"), *nuo = nu ? at(nu, "dispatch_once(&once") : NULL, *nus = nu ? at(nu, "stat(N48_NOUINT_FILE") : NULL;
    CHECK("pin: the stat() lives inside the dispatch_once block of n48_nouint()", nu && nuo && nus && nuo < nus && nus - nu < 400, "once-only");
    const char *fm = at(m_, "const N48Fmt *n48_fmt(MTLPixelFormat f) {"), *fme = fm ? at(fm, "\n}") : NULL, *fmk = fm ? at(fm, "N48F_INT) && n48_nouint()") : NULL;
    // The lookup tests N48F_INT: the unsigned flag together with the signed one, so the kill file turns every integer colour format off.
    CHECK("pin: n48_fmt() (the one colour lookup) answers NULL for an N48F_UINT entry when the kill file exists", fm && fme && fmk && fmk < fme && count(m_, "#define N48F_INT (N48F_UINT | N48F_SINT)") == 1, "the kill file restores today's nil everywhere n48_fmt is used");
    // clear site
    const char *cl = at(m_, "MTLClearColor c = ca.clearColor;"), *cu = cl ? at(cl, "if ([t n48IsUInt]) {") : NULL, *cu32 = cl ? at(cl, ".uint32 = { n48if_clear_u(c.red, cb_)") : NULL, *cf = cl ? at(cl, ".float32 = { (float)c.red") : NULL;
    // The signed-integer arm now stands between the unsigned arm and the float fill, so the span is longer; that nothing leaves the loop in between is checked on the text itself.
    CHECK("pin: the colour clear takes the .uint32 branch for an integer attachment BEFORE the .float32 fill (reachable: same loop, no early exit between)", cl && cu && cu32 && cf && cu > cl && cu32 > cu && cf > cu32 && cf - cl < 1200 &&
          !between(cl, cf, "return") && !between(cl, cf, "continue") && !between(cl, cf, "break") && !between(cl, cf, "goto"), "order clear < isUInt < .uint32 < .float32");
    CHECK("pin: the uint branch is an if/else: the float32 fill is the else arm", cu && cf && at(cu, "} else\n        _cvs[na] = (VkClearValue){ .color = { .float32") != NULL, "else arm");
    // Clear values are written in one place: the three arms (unsigned conversion, signed conversion, float) and, after them, the all-zero fill of a never-written attachment
    // whose pass loads or does not care (never a pass that clears, so it cannot replace a clear colour; all-zero bits are zero in every member of the union).
    CHECK("pin: exactly one colour clear value site per kind (.float32, converted .uint32, converted .int32) and the zero fill of a fresh attachment", count(m_, ".color = { .float32") == 1 && count(m_, ".color = { .uint32") == 2 &&
          count(m_, ".color = { .uint32 = { n48if_clear_u(") == 1 && count(m_, ".color = { .int32 = { n48if_clear_s(") == 1 && count(m_, ".color = { .int32") == 1 &&
          count(m_, "if (freshAtt) { _cvs[na] = (VkClearValue){ .color = { .uint32 = { 0u, 0u, 0u, 0u } } };") == 1 && count(m_, "const BOOL freshAtt = firstLoad && n48_fresh_att_ok(t);") == 1 &&
          count(m_, "const BOOL firstLoad = !wholeImg && (ca.loadAction == MTLLoadActionLoad || ca.loadAction == MTLLoadActionDontCare) && [t layout] == VK_IMAGE_LAYOUT_UNDEFINED;") == 1, "no other clear site");
    CHECK("pin: n48IsUInt is declared and defined once", count(m_, "- (BOOL)n48IsUInt;") == 1 && count(m_, "- (BOOL)n48IsUInt { return _fmt != NULL && (_fmt->flags & N48F_UINT) != 0; }") == 1, "reads the table flag of the texture (views inherit _fmt)");
    // fallback mask
    const char *wm0 = at(m_, "VkColorComponentFlags wm = 0; MTLColorWriteMask m = ca.writeMask;"), *wmr = wm0 ? at(wm0, "wm = n48if_write_mask(fb, (f->flags & N48F_INT) != 0, wm);") : NULL, *wmo = wm0 ? at(wm0, "if (rf && !(rf->outmask") : NULL, *wcb = wm0 ? at(wm0, "_cba[na] = (VkPipelineColorBlendAttachmentState){ .colorWriteMask = wm };") : NULL;
    // The attachment's table flag is N48F_INT now: the fallback is masked off on signed integer attachments as well as on unsigned ones.
    CHECK("pin: the fallback mask rule sits between the descriptor's mask and the blend-attachment state that consumes it", wm0 && wmr && wmo && wcb && wmr > wm0 && wmr < wmo && wmo < wcb, "wm built < rule < outmask rule < _cba");
    CHECK("pin: the rule uses the pipeline's own `fb` (fallback) flag and the attachment's table flag", count(m_, "n48if_write_mask(fb, (f->flags & N48F_INT) != 0, wm)") == 1 && at(m_, "BOOL fb = NO;") != NULL, "same fb that selects n48_fb_fs_spv");
    const char *fbs = at(m_, "_fs = fb ? n48_spv_module(n48_fb_fs_spv"), *fbd = at(m_, "BOOL fb = NO;");
    CHECK("pin: `fb` is set (declared) before both the fallback shader choice and the mask rule", fbd && fbs && wmr && fbd < fbs && fbs < wmr, "declared < module < rule");
    // The channel width is no longer the literal 16: it comes from the format's flags (colour width, and the alpha width where it differs).
    CHECK("pin: all four clear channels go through n48if_clear_u (blue / alpha are invisible in RG16Uint, so only the text can show it)", count(m_, "n48if_clear_u(c.red, cb_)") == 1 && count(m_, "n48if_clear_u(c.green, cb_)") == 1 && count(m_, "n48if_clear_u(c.blue, cb_)") == 1 && count(m_, "n48if_clear_u(c.alpha, ab_)") == 1, "4 of 4");
    CHECK("pin: the widths of the clear are the attachment's own format flags", count(m_, "const unsigned cb_ = n48if2_bits([t n48FmtFlags]), ab_ = n48if2_alpha_bits([t n48FmtFlags]);") == 1 && count(m_, "- (uint32_t)n48FmtFlags { return _fmt ? _fmt->flags : 0; }") == 1, "cb_ / ab_ from n48FmtFlags");
    CHECK("RG16Uint (flags = the unsigned flag alone, 4u) is still cleared with 16 bits in every channel", n48if2_bits(4u) == 16 && n48if2_alpha_bits(4u) == 16, "colour %u alpha %u", n48if2_bits(4u), n48if2_alpha_bits(4u));
    { char *h_ = slurp(dir, "n48_intfmt.h"); CHECK("pin: the converter's NaN guard is `!(v > 0.0)` (a UB cast of NaN gives 0 on arm64 but not on x86, so the value test cannot see it)", h_ && count(h_, "if (!(v > 0.0)) return 0;") == 1, "present"); free(h_); }
    CHECK("pin: the include of n48_intfmt.h", count(m_, "#include \"n48_intfmt.h\"") == 1, "present");
    CHECK("pin: the RADV feature gate is untouched (texture create + pipeline create still check n48_fmt_feats)", count(m_, "n48_fmt_feats(f)") >= 1 && count(m_, "RADV features 0x%x lack") >= 1 && count(m_, "canRT = isDS ?") == 1, "fail-closed gate stays");
    free(m_);
    // The build number grows with every build, so its value is not pinned: it must be a number, and not lower than 19, the first build that carried an integer colour format.
    { char *pl = slurp(dir, "Info.plist"); const char *key = "<key>CFBundleVersion</key>\n\t<string>"; const char *bv = pl ? strstr(pl, key) : NULL; unsigned b = 0; char end = 0;
      CHECK("pin: Info.plist CFBundleVersion is a number, at least 19 (the first build with integer formats)", bv && sscanf(bv + strlen(key), "%u%c", &b, &end) == 2 && end == '<' && b >= 19, "build %u", b); free(pl); }
    printf("%s (%d failed)\n", fails ? "FAILED" : "all passed", fails); return fails ? 1 : 0;
}
