// A buffer and the linear texture over it used in turn inside ONE command buffer (Geekbench 7 RAW: a kernel writes the buffer, MPS reads /
// writes it as a texture, the next kernel reads it as a buffer again).
//   case 1: kernel writes TEXTURE T(A)            -> next kernel reads BUFFER A
//   case 2: kernel writes BUFFER B                -> next kernel reads TEXTURE T(B)
//   case 3: read T(B) first (uploads it), then write BUFFER B, then read T(B) again   (the copy must be refreshed)
//   case 4: write T(A), read BUFFER A, write T(A) again with new values, read BUFFER A again
// each case also with a command buffer per step (must always work).
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
static NSString *src = @"#include <metal_stdlib>\nusing namespace metal;\n"
"kernel void wtex(texture2d<float, access::write> t [[texture(0)]], constant uint &seed [[buffer(0)]], uint2 g [[thread_position_in_grid]]) { t.write(float4(((g.x * 7u + g.y * 13u + seed) % 251u) / 255.0f, (g.x % 256u) / 255.0f, (g.y % 256u) / 255.0f, 1.0f), g); }\n"
"kernel void wbuf(device uchar4 *b [[buffer(0)]], constant uint &seed [[buffer(1)]], constant uint &w [[buffer(2)]], uint2 g [[thread_position_in_grid]]) { b[g.y * w + g.x] = uchar4((g.x * 7u + g.y * 13u + seed) % 251u, g.x % 256u, g.y % 256u, 255u); }\n"
"kernel void rbuf(const device uchar4 *b [[buffer(0)]], device uchar4 *o [[buffer(1)]], constant uint &w [[buffer(2)]], uint2 g [[thread_position_in_grid]]) { o[g.y * w + g.x] = b[g.y * w + g.x]; }\n"
"kernel void rtex(texture2d<float, access::read> t [[texture(0)]], device uchar4 *o [[buffer(0)]], constant uint &w [[buffer(1)]], uint2 g [[thread_position_in_grid]]) { o[g.y * w + g.x] = uchar4(t.read(g) * 255.0f + 0.5f); }\n";
static id<MTLDevice> D; static id<MTLCommandQueue> Q; static id<MTLComputePipelineState> WT, WB, RB, RT; enum { W = 512, H = 384 };
static int bad(id<MTLBuffer> o, uint32_t seed) { const uint8_t *p = o.contents; int n = 0; for (uint32_t y = 0; y < H; y++) for (uint32_t x = 0; x < W; x++) { const uint8_t *q = p + (y * W + x) * 4; if (q[0] != (x * 7u + y * 13u + seed) % 251u || q[1] != x % 256u || q[2] != y % 256u) n++; } return n; }
int main(void) { @autoreleasepool {
  D = MTLCreateSystemDefaultDevice(); Q = [D newCommandQueue]; NSError *e = nil; id<MTLLibrary> l = [D newLibraryWithSource:src options:nil error:&e]; if (!l) { printf("%s\n", e.description.UTF8String); return 1; }
  WT = [D newComputePipelineStateWithFunction:[l newFunctionWithName:@"wtex"] error:&e]; WB = [D newComputePipelineStateWithFunction:[l newFunctionWithName:@"wbuf"] error:&e];
  RB = [D newComputePipelineStateWithFunction:[l newFunctionWithName:@"rbuf"] error:&e]; RT = [D newComputePipelineStateWithFunction:[l newFunctionWithName:@"rtex"] error:&e];
  int fails = 0; const uint32_t w = W;
  for (int sm = 0; sm < 2; sm++) for (int sep = 0; sep < 2; sep++) for (int cs = 1; cs <= 4; cs++) {
    const MTLResourceOptions ro = sm ? MTLResourceStorageModeManaged : MTLResourceStorageModeShared;
    id<MTLBuffer> A = [D newBufferWithLength:W * H * 4 options:ro], o1 = [D newBufferWithLength:W * H * 4 options:0], o2 = [D newBufferWithLength:W * H * 4 options:0];
    memset(A.contents, 0x11, W * H * 4); if (sm) [A didModifyRange:NSMakeRange(0, W * H * 4)]; memset(o1.contents, 0, W * H * 4); memset(o2.contents, 0, W * H * 4);
    MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:W height:H mipmapped:NO]; td.usage = MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite; td.storageMode = A.storageMode;
    id<MTLTexture> T = [A newTextureWithDescriptor:td offset:0 bytesPerRow:W * 4];
    __block id<MTLCommandBuffer> cb = [Q commandBuffer];
    void (^step)(int, uint32_t, id<MTLBuffer>) = ^(int what, uint32_t seed, id<MTLBuffer> out) {   // 0 write tex, 1 write buf, 2 read buf -> out, 3 read tex -> out
      id<MTLComputeCommandEncoder> ce = [cb computeCommandEncoder];
      if (what == 0) { [ce setComputePipelineState:WT]; [ce setTexture:T atIndex:0]; [ce setBytes:&seed length:4 atIndex:0]; }
      else if (what == 1) { [ce setComputePipelineState:WB]; [ce setBuffer:A offset:0 atIndex:0]; [ce setBytes:&seed length:4 atIndex:1]; [ce setBytes:&w length:4 atIndex:2]; }
      else if (what == 2) { [ce setComputePipelineState:RB]; [ce setBuffer:A offset:0 atIndex:0]; [ce setBuffer:out offset:0 atIndex:1]; [ce setBytes:&w length:4 atIndex:2]; }
      else { [ce setComputePipelineState:RT]; [ce setTexture:T atIndex:0]; [ce setBuffer:out offset:0 atIndex:0]; [ce setBytes:&w length:4 atIndex:1]; }
      [ce dispatchThreads:MTLSizeMake(W, H, 1) threadsPerThreadgroup:MTLSizeMake(16, 16, 1)]; [ce endEncoding];
      if (sep) { [cb commit]; [cb waitUntilCompleted]; cb = [Q commandBuffer]; } };
    int b1 = 0, b2 = -1;
    if (cs == 1) { step(0, 5, nil); step(2, 0, o1); }
    else if (cs == 2) { step(1, 9, nil); step(3, 0, o1); }
    else if (cs == 3) { step(3, 0, o2); step(1, 21, nil); step(3, 0, o1); }
    else { step(0, 5, nil); step(2, 0, o2); step(0, 33, nil); step(2, 0, o1); }
    [cb commit]; [cb waitUntilCompleted];
    b1 = bad(o1, cs == 1 ? 5 : cs == 2 ? 9 : cs == 3 ? 21 : 33); if (cs == 4) b2 = bad(o2, 5);
    const int f = b1 != 0 || (b2 > 0); fails += f;
    printf("%-7s %-22s case %d: %s (%d wrong%s)\n", sm ? "managed" : "shared", sep ? "one CB per step" : "ONE command buffer", cs, f ? "FAIL" : "ok", b1, b2 >= 0 ? [NSString stringWithFormat:@", first read %d wrong", b2].UTF8String : "");
  }
  printf("buffer / linear texture in one command buffer: %s\n", fails ? "FAIL" : "PASS"); return fails;
}}
