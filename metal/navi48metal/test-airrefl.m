// test-airrefl.m: Metal 177's reflection from AIR metadata vs Apple's reflection of the same shader (lol-test/truth_*.txt),
// and a parse of every disassembled League of Legends shader in lol-test/mtl.
#import <Foundation/Foundation.h>
#include <CommonCrypto/CommonDigest.h>
#include "n48_spvcheck.h"
#include "n48_xlate.h"
#include "n48_airrefl_objc.inc"
#include "../../lol-test/dump.h"
static n48x_real real; static n48x_deps deps;
static int check(const char *bc, const char *fn, const char *truth) {
    NSData *d = [NSData dataWithContentsOfFile:@(bc)]; char err[512] = "", *t = NULL; size_t l = 0;
    if (deps.air_to_text(deps.ctx, d.bytes, d.length, &t, &l, err, sizeof err) || !t) { printf("reader %s\n", err); return 1; }
    static n48air_fn f; int rc = n48air_parse(t, l, fn, &f);
    if (rc) { printf("%s: parse rc %d\n", fn, rc); return 1; }
    NSString *ours = d_bindings(n48air_objc_bindings(&f)), *want = [NSString stringWithContentsOfFile:@(truth) encoding:NSUTF8StringEncoding error:nil];
    if ([ours isEqualToString:want]) { printf("%s: IDENTICAL to Apple's reflection (%d bindings)\n", fn, f.narg); return 0; }
    printf("%s: DIFFERENT\n--- ours\n%s--- Apple\n%s", fn, ours.UTF8String, want.UTF8String); return 1;
}
int main(void) { @autoreleasepool {
    char err[512] = "";
    if (n48x_real_open(&real, &deps, N48X_GPUC_BASE, NULL, "/usr/local/navi48/libn48xlate.dylib", err, sizeof err)) { printf("open %s\n", err); return 1; }
    int bad = check("../../lol-test/test_vs.bc", "vs", "../../lol-test/truth_vs.txt") + check("../../lol-test/test_fs.bc", "fs", "../../lol-test/truth_fs.txt");
    NSArray *lls = [[[NSFileManager defaultManager] contentsOfDirectoryAtPath:@"../../lol-test/mtl" error:nil] filteredArrayUsingPredicate:[NSPredicate predicateWithFormat:@"self ENDSWITH '.ll'"]];
    int ok = 0, total = 0, binds = 0;
    for (NSString *n in lls) {
        NSData *d = [NSData dataWithContentsOfFile:[@"../../lol-test/mtl" stringByAppendingPathComponent:n]];
        static n48air_fn f; total++;
        if (n48air_parse(d.bytes, d.length, NULL, &f) == 0) { ok++; binds += f.narg; if (ok == 1) printf("LoL sample %s:\n%s", n.UTF8String, [d_bindings(n48air_objc_bindings(&f)) substringToIndex:MIN(1400u, d_bindings(n48air_objc_bindings(&f)).length)].UTF8String); }
        else printf("LoL %s: parse failed\n", n.UTF8String);
    }
    printf("LoL shaders parsed: %d / %d, %d bindings\n", ok, total, binds);
    return bad;
} }
