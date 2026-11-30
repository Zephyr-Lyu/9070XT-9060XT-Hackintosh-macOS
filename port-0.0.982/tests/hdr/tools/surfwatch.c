// surfwatch <iosurface id> <seconds>: mean of a sparse pixel grid of a (display) IOSurface every 100 ms. Read only.
#include <IOSurface/IOSurface.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <time.h>
int main(int argc, char **argv) { if (argc < 3) return 2;
 IOSurfaceRef s = IOSurfaceLookup((IOSurfaceID)atoi(argv[1])); if (!s) { puts("lookup failed"); return 1; }
 size_t w = IOSurfaceGetWidth(s), h = IOSurfaceGetHeight(s), bpr = IOSurfaceGetBytesPerRow(s); uint32_t pf = IOSurfaceGetPixelFormat(s);
 printf("surface %s: %zux%zu bpr %zu format %c%c%c%c\n", argv[1], w, h, bpr, pf >> 24, (pf >> 16) & 255, (pf >> 8) & 255, pf & 255);
 const int n = (int)(atof(argv[2]) * 10);
 for (int i = 0; i < n; i++) { IOSurfaceLock(s, kIOSurfaceLockReadOnly, NULL); const uint8_t *b = IOSurfaceGetBaseAddress(s);
  unsigned long long r = 0, g = 0, bl = 0, c = 0; unsigned mx = 0;
  for (size_t y = h / 20; y < h; y += h / 40) for (size_t x = w / 20; x < w; x += w / 60) { const uint8_t *p = b + y * bpr + x * 4; bl += p[0]; g += p[1]; r += p[2]; if (p[1] > mx) mx = p[1]; c++; }
  IOSurfaceUnlock(s, kIOSurfaceLockReadOnly, NULL);
  struct timespec ts; clock_gettime(CLOCK_REALTIME, &ts);
  printf("%02ld.%01ld mean R %.1f G %.1f B %.1f max G %u seed %u\n", ts.tv_sec % 60, ts.tv_nsec / 100000000, (double)r / c, (double)g / c, (double)bl / c, mx, IOSurfaceGetSeed(s)); usleep(100000); }
 return 0; }
