// Metal 184 check: queue 1 fills a 64 MiB buffer then signals E = 1; queue 2 waits for E = 1 and copies that buffer.
// The copy must see the whole fill (the wait is left to GPU order once the signal is submitted). Repeated 20 times.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
int main(void) {
    @autoreleasepool {
        id<MTLDevice> d = MTLCreateSystemDefaultDevice();
        if (!d) { printf("FAIL no device\n"); return 2; }
        id<MTLCommandQueue> q1 = [d newCommandQueue], q2 = [d newCommandQueue];
        const NSUInteger n = 64u << 20;
        id<MTLBuffer> x = [d newBufferWithLength:n options:MTLResourceStorageModePrivate];
        id<MTLBuffer> y = [d newBufferWithLength:n options:MTLResourceStorageModeShared];
        int bad = 0; NSDate *t0 = [NSDate date];
        for (int it = 0; it < 20; it++) {
            id<MTLSharedEvent> e = [d newSharedEvent];
            uint8_t val = (uint8_t)(0x40 + it);
            id<MTLCommandBuffer> a = [q1 commandBuffer];
            id<MTLBlitCommandEncoder> bl = [a blitCommandEncoder]; [bl fillBuffer:x range:NSMakeRange(0, n) value:val]; [bl endEncoding];
            [a encodeSignalEvent:e value:1];
            [a commit];
            id<MTLCommandBuffer> b = [q2 commandBuffer];
            [b encodeWaitForEvent:e value:1];
            bl = [b blitCommandEncoder]; [bl copyFromBuffer:x sourceOffset:0 toBuffer:y destinationOffset:0 size:n]; [bl endEncoding];
            [b commit]; [b waitUntilCompleted]; [a waitUntilCompleted];
            const uint8_t *p = y.contents;
            for (NSUInteger i = 0; i < n; i += 4093) if (p[i] != val) { bad++; break; }
            if (p[n - 1] != val) bad++;
            if (b.status != MTLCommandBufferStatusCompleted) bad++;
        }
        printf("%s: %d bad of 20, %.3f s\n", bad ? "FAIL" : "PASS", bad, -[t0 timeIntervalSinceNow]);
    }
    return 0;
}
