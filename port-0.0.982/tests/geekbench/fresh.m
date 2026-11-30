// Fresh-buffer cost: allocation, first CPU write (page faults), second write, per storage mode, 40 MiB; and malloc.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#include <mach/mach_time.h>
static double now_ms(void) { static mach_timebase_info_data_t tb; if (!tb.denom) mach_timebase_info(&tb); return (double)mach_absolute_time() * tb.numer / tb.denom / 1e6; }
int main(void) { @autoreleasepool {
  id<MTLDevice> D = MTLCreateSystemDefaultDevice(); const size_t n = 40u << 20; void *src = malloc(n); memset(src, 3, n);
  { double t0 = now_ms(); void *m = malloc(n); double a = now_ms() - t0; t0 = now_ms(); memcpy(m, src, n); double w1 = now_ms() - t0; t0 = now_ms(); memcpy(m, src, n); double w2 = now_ms() - t0;
    printf("%-14s alloc %6.2f ms  first write %6.2f ms  second write %6.2f ms\n", "malloc", a, w1, w2); free(m); }
  const MTLResourceOptions mo[3] = { MTLResourceStorageModeShared, MTLResourceStorageModeManaged, MTLResourceStorageModeManaged }; const char *nm[3] = { "Shared", "Managed", "Managed twin" };
  for (int k = 0; k < 3; k++) for (int rep = 0; rep < 3; rep++) { @autoreleasepool {
    if (k == 2 && rep == 0) { id<MTLBuffer> x = [D newBufferWithLength:4096 options:MTLResourceStorageModeManaged]; [x didModifyRange:NSMakeRange(0, 4)]; }
    double t0 = now_ms(); id<MTLBuffer> b = [D newBufferWithLength:n options:mo[k]]; double a = now_ms() - t0;
    t0 = now_ms(); memcpy(b.contents, src, n); double w1 = now_ms() - t0; t0 = now_ms(); memcpy(b.contents, src, n); double w2 = now_ms() - t0;
    t0 = now_ms(); if (k) [b didModifyRange:NSMakeRange(0, n)]; double dm = now_ms() - t0;
    printf("%-14s alloc %6.2f ms  first write %6.2f ms  second write %6.2f ms  didModifyRange %6.2f ms\n", nm[k], a, w1, w2, dm); } }
}}
