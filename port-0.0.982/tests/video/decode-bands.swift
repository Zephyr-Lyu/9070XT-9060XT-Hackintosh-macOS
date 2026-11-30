// Decodes frames of a movie through VideoToolbox (hardware) and looks for horizontal bands of never-written rows (Resolve shows black stripes).
// Per 8-row strip: the mean luma (NV12 Y plane) or mean of B+G+R (BGRA). Prints the strip pattern of the first frame and a count of "black" strips per frame.
import AVFoundation
import Foundation
let a = CommandLine.arguments
let url = URL(fileURLWithPath: a[1]); let mode = a.count > 2 ? a[2] : "nv12"; let start = Double(a.count > 3 ? a[3] : "60")!; let nfr = Int(a.count > 4 ? a[4] : "10")!
let asset = AVURLAsset(url: url); let sem = DispatchSemaphore(value: 0); var track: AVAssetTrack?
Task { track = try? await asset.loadTracks(withMediaType: .video).first; sem.signal() }; sem.wait()
let reader = try! AVAssetReader(asset: asset)
reader.timeRange = CMTimeRange(start: CMTime(seconds: start, preferredTimescale: 600), duration: CMTime(seconds: 5, preferredTimescale: 600))
let fmt: OSType = mode == "nv12" ? kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange : mode == "f420" ? kCVPixelFormatType_420YpCbCr8BiPlanarFullRange : mode == "p010" ? kCVPixelFormatType_420YpCbCr10BiPlanarVideoRange : kCVPixelFormatType_32BGRA
let out = AVAssetReaderTrackOutput(track: track!, outputSettings: [kCVPixelBufferPixelFormatTypeKey as String: fmt]); out.alwaysCopiesSampleData = false
reader.add(out); reader.startReading()
var k = 0
while k < nfr, let sb = out.copyNextSampleBuffer() {
    guard let pb = CMSampleBufferGetImageBuffer(sb) else { continue }
    CVPixelBufferLockBaseAddress(pb, .readOnly)
    let w = CVPixelBufferGetWidth(pb), h = CVPixelBufferGetHeight(pb)
    let planar = CVPixelBufferIsPlanar(pb)
    let base = planar ? CVPixelBufferGetBaseAddressOfPlane(pb, 0)! : CVPixelBufferGetBaseAddress(pb)!
    let bpr = planar ? CVPixelBufferGetBytesPerRowOfPlane(pb, 0) : CVPixelBufferGetBytesPerRow(pb)
    let p = base.assumingMemoryBound(to: UInt8.self)
    var strips: [Int] = []
    for s in stride(from: 0, to: h, by: 8) {
        var sum = 0, n = 0
        for y in s..<min(s + 8, h) { let row = p + y * bpr; for x in stride(from: 0, to: min(bpr, mode == "bgra" ? w * 4 : (mode == "p010" ? w * 2 : w)), by: 64) { sum += Int(row[x]); n += 1 } }
        strips.append(sum / max(n, 1))
    }
    let dark = strips.filter { $0 <= (mode == "nv12" || mode == "p010" ? 17 : 2) }.count
    if k == 0 { print("\(mode) \(w)x\(h) bpr \(bpr) planar \(planar) iosurface \(CVPixelBufferGetIOSurface(pb) != nil)"); print("strip means (8 rows each, first 48):", strips.prefix(48).map(String.init).joined(separator: " ")) }
    print("frame \(k): \(dark) of \(strips.count) strips dark")
    CVPixelBufferUnlockBaseAddress(pb, .readOnly); k += 1
}
