// Shows a window with real EDR content (float pixels up to 4x SDR white) for N seconds: makes CoreDisplay request headroom, which is
// when it asks for an 'RGhA' / 'l10r' display surface in HDR mode. No Metal in this process (CoreAnimation composites the image).
#import <Cocoa/Cocoa.h>
#import <QuartzCore/QuartzCore.h>
int main(int argc, char **argv) { @autoreleasepool {
    const double secs = argc > 1 ? atof(argv[1]) : 10;
    [NSApplication sharedApplication]; [NSApp setActivationPolicy:NSApplicationActivationPolicyAccessory];
    const size_t w = 512, h = 256; float *px = calloc(w * h * 4, sizeof(float));
    for (size_t y = 0; y < h; y++) for (size_t x = 0; x < w; x++) { float v = 4.0f * (float)x / (float)(w - 1); float *p = px + (y * w + x) * 4; p[0] = v; p[1] = v; p[2] = v; p[3] = 1; }
    CGColorSpaceRef cs = CGColorSpaceCreateWithName(kCGColorSpaceExtendedLinearSRGB);
    CGDataProviderRef dp = CGDataProviderCreateWithData(NULL, px, w * h * 16, NULL);
    CGImageRef img = CGImageCreate(w, h, 32, 128, w * 16, cs, kCGImageAlphaPremultipliedLast | kCGBitmapFloatComponents | kCGBitmapByteOrder32Little, dp, NULL, false, kCGRenderingIntentDefault);
    NSScreen *s = [NSScreen mainScreen];
    NSRect r = NSMakeRect(NSMidX(s.frame) - 300, NSMidY(s.frame) - 150, 600, 300);
    NSWindow *win = [[NSWindow alloc] initWithContentRect:r styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO];
    win.title = @"HDR test (kendiliğinden kapanır)";
    NSView *v = win.contentView; v.wantsLayer = YES;
    CALayer *l = [CALayer layer]; l.frame = v.bounds; l.contents = (__bridge id)img;
    if (@available(macOS 14.0, *)) l.wantsExtendedDynamicRangeContent = YES;
    [v.layer addSublayer:l]; [win orderFrontRegardless];
    for (double t = 0; t < secs; t += 1) {
        [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:1]];
        printf("t=%.0f screen EDR max now %.2f, potential %.2f\n", t + 1, s.maximumExtendedDynamicRangeColorComponentValue, s.maximumPotentialExtendedDynamicRangeColorComponentValue); fflush(stdout);
    }
} return 0; }
