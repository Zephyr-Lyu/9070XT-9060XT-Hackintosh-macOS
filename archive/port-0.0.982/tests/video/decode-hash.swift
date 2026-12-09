// SHA-256 of the decoded NV12 pictures of a movie range (hardware decode through VideoToolbox, as editors do).
// usage: Resolve <movie> <start s> <seconds>   (binary named Resolve: on the driver's allow-list)
// Used on 22 Nov 2026 to show that Navi48VADriver 0.5.6's banded copy gives the same pictures as the single-thread copy
// (/private/tmp/n48va-copy1): run both, compare the hashes.
import AVFoundation
import Foundation
import CryptoKit
let a = CommandLine.arguments
let asset = AVURLAsset(url: URL(fileURLWithPath: a[1])); let sem = DispatchSemaphore(value: 0); var track: AVAssetTrack?
Task { track = try? await asset.loadTracks(withMediaType: .video).first; sem.signal() }; sem.wait()
let reader = try! AVAssetReader(asset: asset)
reader.timeRange = CMTimeRange(start: CMTime(seconds: Double(a[2])!, preferredTimescale: 600), duration: CMTime(seconds: Double(a[3])!, preferredTimescale: 600))
let out = AVAssetReaderTrackOutput(track: track!, outputSettings: [kCVPixelBufferPixelFormatTypeKey as String: kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange]); out.alwaysCopiesSampleData = false
reader.add(out); reader.startReading()
var h = SHA256(); var n = 0
while let sb = out.copyNextSampleBuffer() {
    guard let pb = CMSampleBufferGetImageBuffer(sb) else { continue }
    CVPixelBufferLockBaseAddress(pb, .readOnly)
    for p in 0..<2 { let w = CVPixelBufferGetWidthOfPlane(pb, p) * (p == 1 ? 2 : 1), hh = CVPixelBufferGetHeightOfPlane(pb, p), bpr = CVPixelBufferGetBytesPerRowOfPlane(pb, p); let base = CVPixelBufferGetBaseAddressOfPlane(pb, p)!
        for y in 0..<hh { h.update(bufferPointer: UnsafeRawBufferPointer(start: base + y * bpr, count: w)) } }
    CVPixelBufferUnlockBaseAddress(pb, .readOnly); n += 1
}
print("\(n) frames sha256 \(h.finalize().map { String(format: "%02x", $0) }.joined().prefix(24))")
