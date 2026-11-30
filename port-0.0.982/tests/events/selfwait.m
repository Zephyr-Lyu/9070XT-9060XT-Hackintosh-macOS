// Metal 183 check: ONE buffer signals event E = 1 between two blits and then waits for E = 1 (MoltenVK's vkCmdSetEvent +
// vkCmdWaitEvents in one Vulkan command buffer). Metal 182: the CPU wait before submission never ends (60 s, error). 183: barrier.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
int main(void) {
    @autoreleasepool {
        id<MTLDevice> d = MTLCreateSystemDefaultDevice();
        if (!d) { printf("FAIL no device\n"); return 2; }
        id<MTLCommandQueue> q = [d newCommandQueue];
        id<MTLSharedEvent> e = [d newSharedEvent];
        id<MTLBuffer> a = [d newBufferWithLength:4096 options:MTLResourceStorageModeShared];
        id<MTLBuffer> b = [d newBufferWithLength:4096 options:MTLResourceStorageModeShared];
        id<MTLCommandBuffer> cb = [q commandBuffer];
        id<MTLBlitCommandEncoder> bl = [cb blitCommandEncoder]; [bl fillBuffer:a range:NSMakeRange(0, 4096) value:0x33]; [bl endEncoding];
        [cb encodeSignalEvent:e value:1];
        [cb encodeWaitForEvent:e value:1];
        bl = [cb blitCommandEncoder]; [bl copyFromBuffer:a sourceOffset:0 toBuffer:b destinationOffset:0 size:4096]; [bl endEncoding];
        NSDate *t0 = [NSDate date];
        [cb commit]; [cb waitUntilCompleted];
        double dt = -[t0 timeIntervalSinceNow];
        const uint8_t *p = b.contents;
        BOOL ok = cb.status == MTLCommandBufferStatusCompleted && p[0] == 0x33 && p[4095] == 0x33 && e.signaledValue == 1 && dt < 5;
        printf("%s: status %lu error %s, copy %s, event %llu, %.3f s\n", ok ? "PASS" : "FAIL", (unsigned long)cb.status,
               cb.error ? cb.error.localizedDescription.UTF8String : "none", (p[0] == 0x33 && p[4095] == 0x33) ? "yes" : "no", (unsigned long long)e.signaledValue, dt);
    }
    return 0;
}
