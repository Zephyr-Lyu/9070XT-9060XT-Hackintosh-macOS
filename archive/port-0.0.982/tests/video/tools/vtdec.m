// vtdec: decode the first N pictures of a movie file through AVFoundation / VideoToolbox (hardware when the system offers it) and print one
// hash per picture (visible luma and chroma samples). Run it twice (copy-free decode on / off: /private/tmp/n48va-nosurface) and compare:
// equal hashes = the decoder wrote exactly the same picture. Shows nothing on screen.
//   vtdec <file> [pictures=60] [fourcc=420v|x420|420f|xf20 or ""] [-q] [-soft]   (hardware decoder REQUIRED unless -soft; pictures in decode order)
#import <AVFoundation/AVFoundation.h>
#import <CoreVideo/CoreVideo.h>
#import <VideoToolbox/VideoToolbox.h>
#include <sys/resource.h>
static uint64_t fnv(uint64_t h, const uint8_t *p, size_t n) { for (size_t i = 0; i < n; i++) { h ^= p[i]; h *= 1099511628211ull; } return h; }
static double cpu(void) { struct rusage u; getrusage(RUSAGE_SELF, &u); return u.ru_utime.tv_sec + u.ru_utime.tv_usec / 1e6 + u.ru_stime.tv_sec + u.ru_stime.tv_usec / 1e6; }
int main(int argc, char **argv) { @autoreleasepool {
    if (argc < 2) { fprintf(stderr, "vtdec <file> [pictures] [fourcc] [-q]\n"); return 2; }
    int max = argc > 2 ? atoi(argv[2]) : 60, quiet = 0, soft = 0, nohash = 0;
    for (int i = 3; i < argc; i++) { if (!strcmp(argv[i], "-q")) quiet = 1; if (!strcmp(argv[i], "-soft")) soft = 1; if (!strcmp(argv[i], "-nohash")) nohash = 1; }
    AVURLAsset *a = [AVURLAsset assetWithURL:[NSURL fileURLWithPath:@(argv[1])]];
    AVAssetTrack *t = [[a tracksWithMediaType:AVMediaTypeVideo] firstObject];
    if (!t) { fprintf(stderr, "no video track\n"); return 1; }
    CMFormatDescriptionRef fd = (__bridge CMFormatDescriptionRef)t.formatDescriptions.firstObject;
    FourCharCode c = CMFormatDescriptionGetMediaSubType(fd); CMVideoDimensions dm = CMVideoFormatDescriptionGetDimensions(fd);
    NSNumber *depth = (__bridge NSNumber *)CMFormatDescriptionGetExtension(fd, CFSTR("BitsPerComponent"));
    uint32_t fmt = depth.intValue > 8 ? 'x420' : '420v';
    if (argc > 3 && strlen(argv[3]) == 4) fmt = (uint32_t)argv[3][0] << 24 | (uint32_t)argv[3][1] << 16 | (uint32_t)argv[3][2] << 8 | (uint32_t)argv[3][3];
    printf("codec %c%c%c%c %dx%d %.2f fps, bits %d, output %c%c%c%c\n", c >> 24, c >> 16 & 255, c >> 8 & 255, c & 255, dm.width, dm.height, t.nominalFrameRate,
           depth.intValue, fmt >> 24, fmt >> 16 & 255, fmt >> 8 & 255, fmt & 255);
    NSError *e = nil; AVAssetReader *r = [[AVAssetReader alloc] initWithAsset:a error:&e];
    AVAssetReaderTrackOutput *o = [AVAssetReaderTrackOutput assetReaderTrackOutputWithTrack:t outputSettings:nil];   // compressed samples
    o.alwaysCopiesSampleData = NO; [r addOutput:o];
    if (![r startReading]) { fprintf(stderr, "startReading: %s\n", r.error.description.UTF8String); return 1; }
    VTRegisterSupplementalVideoDecoderIfAvailable(kCMVideoCodecType_VP9);
    static uint32_t ids[4096]; __block int nids = 0;
    __block uint64_t all = 14695981039346656037ull; __block int n = 0, bad = 0; double c0 = cpu(); CFAbsoluteTime t0 = CFAbsoluteTimeGetCurrent();
    VTDecompressionSessionRef vt = NULL;
    OSStatus st = VTDecompressionSessionCreate(NULL, fd, (__bridge CFDictionaryRef)@{(id)kVTVideoDecoderSpecification_RequireHardwareAcceleratedVideoDecoder: @(!soft)},
        (__bridge CFDictionaryRef)@{(id)kCVPixelBufferPixelFormatTypeKey: @(fmt), (id)kCVPixelBufferIOSurfacePropertiesKey: @{}}, NULL, &vt);
    if (st) { fprintf(stderr, "no %s decoder session: %d\n", soft ? "software" : "hardware", (int)st); return 1; }
    CFBooleanRef hw = NULL; VTSessionCopyProperty(vt, kVTDecompressionPropertyKey_UsingHardwareAcceleratedVideoDecoder, NULL, &hw);
    printf("hardware decoder: %s\n", hw == kCFBooleanTrue ? "yes" : "no");
    int fed = 0;
    while (fed < max) {
        CMSampleBufferRef sb = [o copyNextSampleBuffer]; if (!sb) break;
        if (!CMSampleBufferGetNumSamples(sb)) { CFRelease(sb); continue; }
        fed++;
        st = VTDecompressionSessionDecodeFrameWithOutputHandler(vt, sb, 0, NULL, ^(OSStatus status, VTDecodeInfoFlags info, CVImageBufferRef pb, CMTime pts, CMTime dur) {
            if (status || !pb) { bad++; if (bad < 4) fprintf(stderr, "picture %d: status %d\n", n, (int)status); return; }
            { IOSurfaceRef sf = CVPixelBufferGetIOSurface(pb); uint32_t sid = sf ? IOSurfaceGetID(sf) : 0; int k = 0; while (k < nids && ids[k] != sid) k++; if (k == nids && nids < 4096) ids[nids++] = sid; }
            if (nohash) { n++; return; }   // speed runs: decode only
            CVPixelBufferLockBaseAddress(pb, kCVPixelBufferLock_ReadOnly);
            uint64_t h[2] = {14695981039346656037ull, 14695981039346656037ull};
            const uint8_t *base = CVPixelBufferGetBaseAddress(pb); size_t np = CVPixelBufferGetPlaneCount(pb);
            const size_t bps = (fmt == 'x420' || fmt == 'xf20') ? 2 : 1;
            for (size_t p = 0; p < np && p < 2; p++) {
                const uint8_t *q = CVPixelBufferGetBaseAddressOfPlane(pb, p); size_t bpr = CVPixelBufferGetBytesPerRowOfPlane(pb, p);
                size_t w = CVPixelBufferGetWidthOfPlane(pb, p) * bps * (p ? 2 : 1), hh = CVPixelBufferGetHeightOfPlane(pb, p);
                for (size_t y = 0; y < hh; y++) h[p] = fnv(h[p], q + y * bpr, w);
            }
            if (!n) { IOSurfaceRef s = CVPixelBufferGetIOSurface(pb);
                printf("buffer %zux%zu planes %zu, luma +%ld pitch %zu, chroma +%ld pitch %zu, alloc %zu, iosurface %s\n", CVPixelBufferGetWidth(pb), CVPixelBufferGetHeight(pb), np,
                       (long)((const uint8_t *)CVPixelBufferGetBaseAddressOfPlane(pb, 0) - base), CVPixelBufferGetBytesPerRowOfPlane(pb, 0),
                       np > 1 ? (long)((const uint8_t *)CVPixelBufferGetBaseAddressOfPlane(pb, 1) - base) : 0L, np > 1 ? CVPixelBufferGetBytesPerRowOfPlane(pb, 1) : 0,
                       s ? IOSurfaceGetAllocSize(s) : CVPixelBufferGetDataSize(pb), s ? "yes" : "no"); }
            if (!quiet) printf("%4d %9.4f %016llx %016llx\n", n, CMTimeGetSeconds(pts), h[0], h[1]);
            all = fnv(all, (const uint8_t *)h, sizeof h);
            CVPixelBufferUnlockBaseAddress(pb, kCVPixelBufferLock_ReadOnly); n++;
        });
        if (st && bad++ < 4) fprintf(stderr, "decode call %d: %d\n", fed, (int)st);
        CFRelease(sb);
    }
    VTDecompressionSessionWaitForAsynchronousFrames(vt); VTDecompressionSessionInvalidate(vt); CFRelease(vt);
    if (bad) printf("FAILED pictures: %d\n", bad);
    double wall = CFAbsoluteTimeGetCurrent() - t0;
    printf("pictures %d, all %016llx, wall %.2f s (%.1f fps), own cpu %.2f s, distinct surfaces %d\n", n, all, wall, n / (wall > 0 ? wall : 1), cpu() - c0, nids);
    [r cancelReading];
} return 0; }
