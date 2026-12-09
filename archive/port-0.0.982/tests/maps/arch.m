// Maps crash repro: a specialized function (function constants) asked for with a binary archive of this device in the descriptor.
// Metal's MultiLevelFunctionCache sends -newSpecializedFunctionWithHash:libraryPath: to every archive; Metal <= 223 had no such method.
#import <Metal/Metal.h>
int main(void) { @autoreleasepool {
    id<MTLDevice> d = MTLCreateSystemDefaultDevice(); if (!d) { printf("FAIL no device\n"); return 1; }
    NSString *src = @"#include <metal_stdlib>\nusing namespace metal;\nconstant int K [[function_constant(0)]];\n"
                     "kernel void k(device int *o [[buffer(0)]], uint i [[thread_position_in_grid]]) { o[i] = K + (int)i; }\n";
    NSError *e = nil; id<MTLLibrary> lib = [d newLibraryWithSource:src options:nil error:&e]; if (!lib) { printf("FAIL lib %s\n", e.description.UTF8String); return 1; }
    id<MTLBinaryArchive> ar = [d newBinaryArchiveWithDescriptor:[MTLBinaryArchiveDescriptor new] error:&e];
    printf("archive %s\n", ar ? NSStringFromClass([(id)ar class]).UTF8String : "nil");
    MTLFunctionConstantValues *cv = [MTLFunctionConstantValues new]; int k = 40; [cv setConstantValue:&k type:MTLDataTypeInt atIndex:0];
    MTLFunctionDescriptor *fd = [MTLFunctionDescriptor functionDescriptor]; fd.name = @"k"; fd.constantValues = cv; if (ar) fd.binaryArchives = @[ar];
    id<MTLFunction> fn = [lib newFunctionWithDescriptor:fd error:&e]; if (!fn) { printf("FAIL fn %s\n", e.description.UTF8String); return 1; }
    id<MTLComputePipelineState> ps = [d newComputePipelineStateWithFunction:fn error:&e]; if (!ps) { printf("FAIL pso %s\n", e.description.UTF8String); return 1; }
    id<MTLBuffer> b = [d newBufferWithLength:64 * 4 options:MTLResourceStorageModeShared];
    id<MTLCommandQueue> q = [d newCommandQueue]; id<MTLCommandBuffer> cb = [q commandBuffer]; id<MTLComputeCommandEncoder> ce = [cb computeCommandEncoder];
    [ce setComputePipelineState:ps]; [ce setBuffer:b offset:0 atIndex:0]; [ce dispatchThreads:MTLSizeMake(64,1,1) threadsPerThreadgroup:MTLSizeMake(64,1,1)]; [ce endEncoding];
    [cb commit]; [cb waitUntilCompleted];
    int *o = b.contents; int bad = 0; for (int i = 0; i < 64; i++) bad += o[i] != 40 + i;
    printf("%s specialized function with archive: o[0]=%d o[63]=%d\n", bad ? "FAIL" : "PASS", o[0], o[63]); return bad != 0;
}}
