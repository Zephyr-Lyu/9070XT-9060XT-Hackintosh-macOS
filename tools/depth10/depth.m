// depth: show / switch the main display's colour depth (24-bit ARGB8888 <-> 30-bit ARGB2101010) at the same size and rate.
//   depth          list the current mode and its depth variants
//   depth 30|24    switch to that depth (kept across restarts)
#import <Foundation/Foundation.h>
#import <CoreGraphics/CoreGraphics.h>
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
static int bits(CGDisplayModeRef m) {
    // CGDisplayModeCopyPixelEncoding says 8-bit for both variants on macOS 26; the mode description has BitsPerSample.
    CFStringRef d = CFCopyDescription(m); int b = 0;
    if (d) { char buf[4096]; if (CFStringGetCString(d, buf, sizeof buf, kCFStringEncodingUTF8)) {
        if (strstr(buf, "BitsPerSample = 10;")) b = 30; else if (strstr(buf, "BitsPerSample = 8;")) b = 24; } CFRelease(d); }
    return b;
}
static void show(const char *tag, CGDisplayModeRef m) {
    printf("%s %zux%zu (pixels %zux%zu) %.2f Hz, mode id 0x%x, %d-bit\n", tag, CGDisplayModeGetWidth(m), CGDisplayModeGetHeight(m),
           CGDisplayModeGetPixelWidth(m), CGDisplayModeGetPixelHeight(m), CGDisplayModeGetRefreshRate(m), CGDisplayModeGetIODisplayModeID(m), bits(m));
}
int main(int argc, char **argv) {
    @autoreleasepool {
        const CGDirectDisplayID d = CGMainDisplayID();
        CGDisplayModeRef cur = CGDisplayCopyDisplayMode(d);
        if (!cur) { fprintf(stderr, "no current mode\n"); return 1; }
        show("now:", cur);
        NSDictionary *opt = @{ (__bridge NSString *)kCGDisplayShowDuplicateLowResolutionModes: @YES };
        CFArrayRef all = CGDisplayCopyAllDisplayModes(d, (__bridge CFDictionaryRef)opt);
        const int want = argc > 1 ? atoi(argv[1]) : 0;
        CGDisplayModeRef pick = NULL;
        for (CFIndex i = 0; all && i < CFArrayGetCount(all); i++) {
            CGDisplayModeRef m = (CGDisplayModeRef)CFArrayGetValueAtIndex(all, i);
            if (CGDisplayModeGetIODisplayModeID(m) != CGDisplayModeGetIODisplayModeID(cur) || CGDisplayModeGetWidth(m) != CGDisplayModeGetWidth(cur) ||
                CGDisplayModeGetHeight(m) != CGDisplayModeGetHeight(cur) || CGDisplayModeGetPixelWidth(m) != CGDisplayModeGetPixelWidth(cur)) continue;
            show("  variant:", m);
            if (want && bits(m) == want) pick = m;
        }
        if (want) {
            if (!pick) { fprintf(stderr, "no %d-bit variant of the current mode\n", want); return 2; }
            CGDisplayConfigRef cfg = NULL;
            CGError e = CGBeginDisplayConfiguration(&cfg);
            if (!e) e = CGConfigureDisplayWithDisplayMode(cfg, d, pick, NULL);
            if (!e) e = CGCompleteDisplayConfiguration(cfg, kCGConfigurePermanently); else if (cfg) CGCancelDisplayConfiguration(cfg);
            printf("switch to %d-bit: %s (CGError %d)\n", want, e ? "FAILED" : "done", e);
            CGDisplayModeRef now = CGDisplayCopyDisplayMode(d); if (now) { show("now:", now); CGDisplayModeRelease(now); }
            if (e) return 3;
        }
        if (all) CFRelease(all);
        CGDisplayModeRelease(cur);
    }
    return 0;
}
