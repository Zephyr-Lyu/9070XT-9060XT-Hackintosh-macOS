// modes.c: every display mode CoreGraphics offers for every online display (pixel size, point size, refresh rate), and the current one.
//   cc -O1 -framework CoreGraphics -framework CoreFoundation -o modes modes.c && ./modes
#include <CoreGraphics/CoreGraphics.h>
#include <stdio.h>
int main(void) {
    CGDirectDisplayID d[8]; uint32_t n = 0; CGGetOnlineDisplayList(8, d, &n);
    for (uint32_t i = 0; i < n; i++) {
        CGDisplayModeRef cur = CGDisplayCopyDisplayMode(d[i]);
        printf("display %u (vendor %u model %u)%s: current %zux%zu px, %zux%zu pt, %.2f Hz\n", d[i], CGDisplayVendorNumber(d[i]), CGDisplayModelNumber(d[i]), CGDisplayIsMain(d[i]) ? " MAIN" : "",
               CGDisplayModeGetPixelWidth(cur), CGDisplayModeGetPixelHeight(cur), CGDisplayModeGetWidth(cur), CGDisplayModeGetHeight(cur), CGDisplayModeGetRefreshRate(cur));
        const void *k[1] = { kCGDisplayShowDuplicateLowResolutionModes }; const void *v[1] = { kCFBooleanTrue };
        CFDictionaryRef o = CFDictionaryCreate(NULL, k, v, 1, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
        CFArrayRef a = CGDisplayCopyAllDisplayModes(d[i], o); CFIndex m = a ? CFArrayGetCount(a) : 0;
        for (CFIndex j = 0; j < m; j++) { CGDisplayModeRef md = (CGDisplayModeRef)CFArrayGetValueAtIndex(a, j);
            printf("   %5zux%-5zu px  %5zux%-5zu pt  %7.2f Hz  flags 0x%x%s\n", CGDisplayModeGetPixelWidth(md), CGDisplayModeGetPixelHeight(md), CGDisplayModeGetWidth(md), CGDisplayModeGetHeight(md),
                   CGDisplayModeGetRefreshRate(md), CGDisplayModeGetIOFlags(md), CGDisplayModeIsUsableForDesktopGUI(md) ? "" : " (not for desktop)"); }
    }
    return 0;
}
