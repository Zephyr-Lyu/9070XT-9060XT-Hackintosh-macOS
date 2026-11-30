// test-airrefl-cl.m: Metal 218 - the AIR reflection of OpenCL kernels (Apple's OpenCL on Metal) must list EVERY kernel argument in
// argument order: by-value arguments ("air.constant") as constant buffers, __local pointers as threadgroup memory.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#include "n48_airrefl_objc.inc"
static int check(const char *ll, const char *want) {
    NSData *d = [NSData dataWithContentsOfFile:@(ll)]; static n48air_fn f;
    if (!d || n48air_parse(d.bytes, d.length, NULL, &f)) { printf("FAIL %s: parse\n", ll); return 1; }
    NSMutableString *got = [NSMutableString string];
    for (id<MTLBinding> b in n48air_objc_bindings(&f)) {
        const char k = b.type == MTLBindingTypeBuffer ? 'B' : b.type == MTLBindingTypeThreadgroupMemory ? 'L' : b.type == MTLBindingTypeTexture ? 'T' : 'S';
        [got appendFormat:@"%c%lu ", k, (unsigned long)b.index];
    }
    int ok = [got isEqualToString:@(want)];
    printf("%s %s: %s\n", ok ? "PASS" : "FAIL", strrchr(ll, '/') + 1, got.UTF8String);
    if (!ok) printf("     want %s\n", want);
    return !ok;
}
int main(void) { @autoreleasepool {
    const char *o = "../../lol-test/ocl/";
    char p[512]; int bad = 0;
#define C(f, w) snprintf(p, sizeof p, "%s%s", o, f), bad += check(p, w)
    C("bc/__entry_add.ll", "B0 B1 B2 B3 ");
    C("bc/__entry_k_local.ll", "B0 L0 B1 ");
    C("bc/__entry_k_image.ll", "T0 T1 S0 ");
    C("bc/__entry_k_struct.ll", "B0 B1 B2 B3 ");
    C("bc/__entry_k_img3.ll", "T0 B0 ");
    C("gbbc/p.ll", "B0 B1 B2 B3 B4 B5 B6 B7 B8 B9 B10 B11 B12 B13 ");
    // the by-value struct keeps its members; the __local argument reports its element size
    { NSData *d = [NSData dataWithContentsOfFile:@"../../lol-test/ocl/bc/__entry_k_struct.ll"]; static n48air_fn f; n48air_parse(d.bytes, d.length, NULL, &f);
      id<MTLBufferBinding> s = (id<MTLBufferBinding>)n48air_objc_bindings(&f)[1];
      int ok = s.bufferStructType.members.count == 3 && s.bufferDataSize == 32 && s.bufferDataType == MTLDataTypeStruct;
      printf("%s struct S by value: %lu members, size %lu\n", ok ? "PASS" : "FAIL", (unsigned long)s.bufferStructType.members.count, (unsigned long)s.bufferDataSize); bad += !ok; }
    { NSData *d = [NSData dataWithContentsOfFile:@"../../lol-test/ocl/bc/__entry_k_local.ll"]; static n48air_fn f; n48air_parse(d.bytes, d.length, NULL, &f);
      id<MTLThreadgroupBinding> t = (id<MTLThreadgroupBinding>)n48air_objc_bindings(&f)[1];
      int ok = t.threadgroupMemoryDataSize == 4 && t.threadgroupMemoryAlignment == 4;
      printf("%s __local: data size %lu align %lu\n", ok ? "PASS" : "FAIL", (unsigned long)t.threadgroupMemoryDataSize, (unsigned long)t.threadgroupMemoryAlignment); bad += !ok; }
    printf("%s (%d failed)\n", bad ? "FAILED" : "ALL PASS", bad);
    return bad != 0;
} }
