// win.m: an on-screen window with a CAMetalLayer; frames are cleared to a colour and presented the way games do it.
//   win cb     -> [commandBuffer presentDrawable:drawable]; [commandBuffer commit]      (what games do)
//   win direct -> [commandBuffer commit]; [drawable present]
// Counts the drawables that report having been presented (addPresentedHandler / presentedTime) in ~3 seconds.
#import <Cocoa/Cocoa.h>
#import <Metal/Metal.h>
#import <QuartzCore/QuartzCore.h>
int main(int argc, char **argv) { @autoreleasepool {
    const BOOL viaCB = !(argc > 1 && !strcmp(argv[1], "direct")); const BOOL view = argc > 2 && !strcmp(argv[2], "view");
    [NSApplication sharedApplication]; [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];
    const BOOL full = getenv("FULL") != NULL; const int dw = getenv("W") ? atoi(getenv("W")) : 1280, dh = getenv("H") ? atoi(getenv("H")) : 720;
    NSWindow *w = [[NSWindow alloc] initWithContentRect:(full ? [NSScreen mainScreen].frame : NSMakeRect(200, 200, 640, 360)) styleMask:(full ? NSWindowStyleMaskBorderless : NSWindowStyleMaskTitled) backing:NSBackingStoreBuffered defer:NO];
    if (full) { [w setLevel:NSMainMenuWindowLevel + 1]; [w setOpaque:YES]; [w setHidesOnDeactivate:NO]; }
    id<MTLDevice> dev = MTLCreateSystemDefaultDevice(); if (!dev) return 1;
    CAMetalLayer *layer = [CAMetalLayer layer]; layer.device = dev; layer.pixelFormat = MTLPixelFormatBGRA8Unorm_sRGB; layer.framebufferOnly = NO; layer.drawableSize = CGSizeMake(dw, dh); layer.opaque = YES;
    w.contentView.wantsLayer = YES; w.contentView.layer = layer; [w setTitle:@"n48 present test"]; [w makeKeyAndOrderFront:nil]; [NSApp activateIgnoringOtherApps:YES];
    id<MTLCommandQueue> q = [dev newCommandQueue];
    __block int presented = 0, scheduled = 0, completed = 0; int frames = 0, nilDrawables = 0; CFTimeInterval firstPT = 0;
    NSDate *end = [NSDate dateWithTimeIntervalSinceNow:(getenv("SECS") ? atof(getenv("SECS")) : 3.0)];
    NSMutableArray *keep = [NSMutableArray array];
    while ([end timeIntervalSinceNow] > 0) { @autoreleasepool {
        NSEvent *ev; while ((ev = [NSApp nextEventMatchingMask:NSEventMaskAny untilDate:nil inMode:NSDefaultRunLoopMode dequeue:YES])) [NSApp sendEvent:ev];
        id<CAMetalDrawable> d = [layer nextDrawable]; if (!d) { nilDrawables++; continue; }
        id<MTLTexture> target = view ? [d.texture newTextureViewWithPixelFormat:MTLPixelFormatBGRA8Unorm] : d.texture;
        MTLRenderPassDescriptor *rp = [MTLRenderPassDescriptor renderPassDescriptor];
        rp.colorAttachments[0].texture = target; rp.colorAttachments[0].loadAction = MTLLoadActionClear; rp.colorAttachments[0].storeAction = MTLStoreActionStore;
        rp.colorAttachments[0].clearColor = MTLClearColorMake((frames / 30) % 2, 0.6, 0.1, 1);
        id<MTLCommandBuffer> cb = [q commandBuffer]; [[cb renderCommandEncoderWithDescriptor:rp] endEncoding];
        [d addPresentedHandler:^(id<MTLDrawable> dr) { (void)dr; presented++; }];
        [cb addScheduledHandler:^(id<MTLCommandBuffer> c) { (void)c; scheduled++; }]; [cb addCompletedHandler:^(id<MTLCommandBuffer> c) { (void)c; completed++; }];
        if (viaCB) { [cb presentDrawable:d]; [cb commit]; } else { [cb commit]; [cb waitUntilScheduled]; [d present]; }
        [keep addObject:d]; if (keep.count > 3) [keep removeObjectAtIndex:0];
        frames++;
    } }
    [NSThread sleepForTimeInterval:0.3];
    for (id<CAMetalDrawable> d in keep) if (d.presentedTime > 0 && !firstPT) firstPT = d.presentedTime;
    printf("%s%s: frames %d, nil drawables %d, scheduled %d, completed %d, presented callbacks %d, a recent drawable's presentedTime %s\n", viaCB ? "presentDrawable:" : "[drawable present]", view ? " (through a view)" : "", frames, nilDrawables, scheduled, completed, presented, firstPT > 0 ? "set" : "0");
} return 0; }
