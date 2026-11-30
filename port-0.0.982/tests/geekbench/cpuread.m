// CPU read/write speed of buffer contents per storage mode (32 MiB), against malloc'd memory.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#include <mach/mach_time.h>
static double now_ms(void) { static mach_timebase_info_data_t tb; if (!tb.denom) mach_timebase_info(&tb); return (double)mach_absolute_time() * tb.numer / tb.denom / 1e6; }
static void test(const char *name, void *p, size_t n) {
  void *tmp = malloc(n); memset(tmp, 1, n);
  double w = 0, r = 0; volatile uint64_t sum = 0;
  for (int k = 0; k < 2; k++) { double t0 = now_ms(); memcpy(p, tmp, n); w = now_ms() - t0;
    t0 = now_ms(); memcpy(tmp, p, n); r = now_ms() - t0; for (size_t i = 0; i < n; i += 4096) sum += ((uint8_t *)tmp)[i]; }
  printf("%-14s write %7.0f MB/s   read %7.0f MB/s (%llu)\n", name, n / 1e3 / w, n / 1e3 / r, (unsigned long long)sum); free(tmp);
}
int main(void) { @autoreleasepool {
  id<MTLDevice> D = MTLCreateSystemDefaultDevice(); const size_t n = 32u << 20;
  void *m = malloc(n); memset(m, 0, n); test("malloc", m, n);
  id<MTLBuffer> s = [D newBufferWithLength:n options:MTLResourceStorageModeShared]; test("Shared", s.contents, n);
  id<MTLBuffer> g = [D newBufferWithLength:n options:MTLResourceStorageModeManaged]; test("Managed", g.contents, n);
  [g didModifyRange:NSMakeRange(0, 4)];
  id<MTLBuffer> t = [D newBufferWithLength:n options:MTLResourceStorageModeManaged]; test("Managed twin", t.contents, n);
}}
