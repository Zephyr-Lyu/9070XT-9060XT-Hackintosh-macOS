// vframes.m: reads every frame of a video (AVAssetReader), writes for each a 96x54 grey signature and the presentation time into <out>.sig
// (uint32 count, then per frame: double pts, 5184 bytes), and saves frames [first, first+count) as 480x270 PPM files for viewing.
//   vframes <movie> <out prefix> [first frame to save] [count]
#import <AVFoundation/AVFoundation.h>
#import <CoreVideo/CoreVideo.h>
enum { SW = 96, SH = 54, PW = 480, PH = 270 };
int main(int argc, char **argv) { @autoreleasepool {
    if (argc < 3) return 2;
    const long first = argc > 3 ? atol(argv[3]) : -1, cnt = argc > 4 ? atol(argv[4]) : 0;
    AVURLAsset *a = [AVURLAsset URLAssetWithURL:[NSURL fileURLWithPath:@(argv[1])] options:nil];
    AVAssetTrack *t = [[a tracksWithMediaType:AVMediaTypeVideo] firstObject]; if (!t) { printf("no video track\n"); return 1; }
    printf("track %.0fx%.0f, nominal %.2f fps, duration %.2f s\n", t.naturalSize.width, t.naturalSize.height, t.nominalFrameRate, CMTimeGetSeconds(a.duration));
    NSError *e = nil; AVAssetReader *r = [AVAssetReader assetReaderWithAsset:a error:&e];
    AVAssetReaderTrackOutput *o = [AVAssetReaderTrackOutput assetReaderTrackOutputWithTrack:t outputSettings:@{ (id)kCVPixelBufferPixelFormatTypeKey: @(kCVPixelFormatType_32BGRA) }];
    o.alwaysCopiesSampleData = NO; [r addOutput:o]; if (![r startReading]) { printf("reader: %s\n", r.error.description.UTF8String); return 1; }
    FILE *f = fopen([[NSString stringWithFormat:@"%s.sig", argv[2]] UTF8String], "wb"); uint32_t n = 0; fwrite(&n, 4, 1, f);
    CMSampleBufferRef sb;
    while ((sb = [o copyNextSampleBuffer])) {
        CVImageBufferRef ib = CMSampleBufferGetImageBuffer(sb);
        if (ib) {
            CVPixelBufferLockBaseAddress(ib, kCVPixelBufferLock_ReadOnly);
            const size_t w = CVPixelBufferGetWidth(ib), h = CVPixelBufferGetHeight(ib), bpr = CVPixelBufferGetBytesPerRow(ib); const uint8_t *p = CVPixelBufferGetBaseAddress(ib);
            uint8_t sig[SW * SH];
            for (int y = 0; y < SH; y++) for (int x = 0; x < SW; x++) {   // mean of a 4x4 sample grid inside the cell
                unsigned s = 0; for (int j = 0; j < 4; j++) for (int i = 0; i < 4; i++) { const size_t px = (x * 4 + i) * w / (SW * 4), py = (y * 4 + j) * h / (SH * 4); const uint8_t *q = p + py * bpr + px * 4; s += (q[0] + 2 * q[1] + q[2]) / 4; }
                sig[y * SW + x] = (uint8_t)(s / 16);
            }
            const double pts = CMTimeGetSeconds(CMSampleBufferGetPresentationTimeStamp(sb)); fwrite(&pts, 8, 1, f); fwrite(sig, 1, sizeof sig, f);
            if ((long)n >= first && (long)n < first + cnt) {
                FILE *g = fopen([[NSString stringWithFormat:@"%s-%05u.ppm", argv[2], n] UTF8String], "wb"); fprintf(g, "P6\n%d %d\n255\n", PW, PH);
                for (int y = 0; y < PH; y++) for (int x = 0; x < PW; x++) { const uint8_t *q = p + (size_t)(y * h / PH) * bpr + (size_t)(x * w / PW) * 4; fputc(q[2], g); fputc(q[1], g); fputc(q[0], g); }
                fclose(g);
            }
            CVPixelBufferUnlockBaseAddress(ib, kCVPixelBufferLock_ReadOnly); n++;
        }
        CFRelease(sb);
    }
    fseek(f, 0, SEEK_SET); fwrite(&n, 4, 1, f); fclose(f); printf("frames %u, reader status %ld\n", n, (long)r.status);
} return 0; }
