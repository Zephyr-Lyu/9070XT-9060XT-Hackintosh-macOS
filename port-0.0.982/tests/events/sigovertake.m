// Metal 182 check: on ONE queue, buffer A waits for event E = 1, buffer B (committed AFTER A) only signals E = 1
// (MoltenVK's acquire-signal pattern). Metal 181: A blocks the queue thread, B never runs -> A times out after 60 s.
// Metal 182: B's promise releases A. Build: clang -fobjc-arc -framework Foundation -framework Metal sigovertake.m -o Chess ; run ./Chess
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
int main(void) {
    @autoreleasepool {
        id<MTLDevice> d = MTLCreateSystemDefaultDevice();
        if (!d) { printf("FAIL no device\n"); return 2; }
        id<MTLCommandQueue> q = [d newCommandQueue];
        id<MTLSharedEvent> e = [d newSharedEvent];
        id<MTLBuffer> buf = [d newBufferWithLength:4096 options:MTLResourceStorageModeShared];
        id<MTLCommandBuffer> a = [q commandBuffer];
        [a encodeWaitForEvent:e value:1];
        id<MTLBlitCommandEncoder> bl = [a blitCommandEncoder];
        [bl fillBuffer:buf range:NSMakeRange(0, 4096) value:0x5a];
        [bl endEncoding];
        id<MTLCommandBuffer> b = [q commandBuffer];
        [b encodeSignalEvent:e value:1];
        NSDate *t0 = [NSDate date];
        [a commit];
        [b commit];
        [a waitUntilCompleted];
        [b waitUntilCompleted];
        double dt = -[t0 timeIntervalSinceNow];
        const uint8_t *p = buf.contents;
        BOOL filled = p[0] == 0x5a && p[4095] == 0x5a;
        printf("%s: A status %lu error %s, B status %lu, event %llu, fill %s, %.3f s\n",
               (a.status == MTLCommandBufferStatusCompleted && filled && dt < 5) ? "PASS" : "FAIL",
               (unsigned long)a.status, a.error ? a.error.localizedDescription.UTF8String : "none", (unsigned long)b.status,
               (unsigned long long)e.signaledValue, filled ? "yes" : "no", dt);
    }
    return 0;
}
