#import "dump.h"
#import <objc/message.h>
static NSString *src = @"#include <metal_stdlib>\nusing namespace metal;\n"
 "struct Inner { float f; packed_float3 pv; float4 arr[3]; };\n"
 "struct U { float3 a; float4x4 m; packed_float3 k; float s; uint u; int2 i2; float2 f2; float4 fa[8]; Inner in1; Inner ins[2]; float3x3 m3; half4 h; bool b; };\n"
 "struct SB { float4 v; };\n"
 "struct VIn { float2 p [[attribute(0)]]; float4 c [[attribute(3)]]; };\nstruct VOut { float4 pos [[position]]; float4 c; };\n"
 "vertex VOut vs(VIn in [[stage_in]], constant U& PerDraw [[buffer(4)]], const device SB* Structured [[buffer(28)]], uint vid [[vertex_id]]) { VOut o; o.pos = PerDraw.m * float4(in.p,0,1) + Structured[vid].v; o.c = in.c; return o; }\n"
 "fragment float4 fs(VOut in [[stage_in]], constant U& Globals [[buffer(17)]], device SB* Out [[buffer(2)]], texture2d<float> Diffuse [[texture(0)]], texture2d_array<float> Arr [[texture(1)]], texturecube_array<float> Ibl [[texture(2)]],"
 " texture3d<uint> Clu [[texture(8)]], depth2d<float> Sh [[texture(9)]], texturecube<half> Cu [[texture(10)]], texture2d<int> It [[texture(11)]], texture2d_ms<float> Ms [[texture(12)]], texture2d<float, access::read> Rd [[texture(13)]], array<texture2d<float>, 4> TA [[texture(20)]],"
 " sampler Smp [[sampler(0)]], sampler Smp2 [[sampler(15)]]) {"
 " Out[0].v = Globals.fa[1]; float4 r = Diffuse.sample(Smp, in.c.xy) + Arr.sample(Smp2, in.c.xy, 0) + Ibl.sample(Smp, in.c.xyz, 0) + float4(Clu.read(uint3(0)).x) + float4(Sh.sample(Smp, in.c.xy)) + float4(Cu.sample(Smp, in.c.xyz)) + float4(It.read(uint2(0)).x) + Ms.read(uint2(0), 0) + Rd.read(uint2(0)) + TA[2].sample(Smp, in.c.xy); return r + Globals.ins[1].arr[2] + float4(Globals.m3[0], 1) + float4(Globals.h); }\n";
int main(void) { @autoreleasepool {
    id<MTLDevice> dev = MTLCreateSystemDefaultDevice(); if (!dev) return 1;
    NSError *e = nil; id<MTLLibrary> lib = [dev newLibraryWithSource:src options:nil error:&e]; if (!lib) { printf("library: %s\n", e.description.UTF8String); return 1; }
    for (NSString *n in @[@"vs", @"fs"]) {
        id fn = [lib newFunctionWithName:n];
        id lr = ((id (*)(id, SEL, id))objc_msgSend)(lib, NSSelectorFromString(@"reflectionForFunctionWithName:"), n);
        [d_bindings([lr valueForKey:@"bindings"]) writeToFile:[NSString stringWithFormat:@"truth_%@.txt", n] atomically:YES encoding:NSUTF8StringEncoding error:nil];
        NSData *bc = ((NSData *(*)(id, SEL))objc_msgSend)(fn, NSSelectorFromString(@"bitcodeData"));
        [bc writeToFile:[NSString stringWithFormat:@"test_%@.bc", n] atomically:YES];
        printf("%s: %lu bindings, bitcode %lu bytes\n", n.UTF8String, (unsigned long)[[lr valueForKey:@"bindings"] count], (unsigned long)bc.length);
    }
} return 0; }
