// Hardware decode rate of a movie (VideoToolbox through AVAssetReader, as editors do): frames per second for N seconds of the file.
// Mode "nv12" = the decoder's own output (no conversion); "bgra" = converted to 32BGRA (what many apps ask for); "scale" = BGRA scaled to 1080p.
import AVFoundation
import Foundation
let args = CommandLine.arguments
let url = URL(fileURLWithPath: args[1]); let secs = Double(args.count > 2 ? args[2] : "20")!; let mode = args.count > 3 ? args[3] : "nv12"
let asset = AVURLAsset(url: url)
let sem = DispatchSemaphore(value: 0); var track: AVAssetTrack?
Task { track = try? await asset.loadTracks(withMediaType: .video).first; sem.signal() }; sem.wait()
guard let t = track else { print("no video track"); exit(1) }
let reader = try! AVAssetReader(asset: asset)
reader.timeRange = CMTimeRange(start: CMTime(seconds: Double(args.count > 4 ? args[4] : "60")!, preferredTimescale: 600), duration: CMTime(seconds: secs, preferredTimescale: 600))
var settings: [String: Any] = [kCVPixelBufferPixelFormatTypeKey as String: mode == "nv12" ? kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange : kCVPixelFormatType_32BGRA]
if mode == "scale" { settings[kCVPixelBufferWidthKey as String] = 1920; settings[kCVPixelBufferHeightKey as String] = 1080 }
let out = AVAssetReaderTrackOutput(track: t, outputSettings: settings); out.alwaysCopiesSampleData = false
reader.add(out); reader.startReading()
let t0 = Date(); var n = 0
while let sb = out.copyNextSampleBuffer() { if CMSampleBufferGetImageBuffer(sb) != nil { n += 1 } }
let dt = Date().timeIntervalSince(t0)
print(String(format: "%@: %d frames in %.2f s = %.0f frames/s (%.1fx real time at 60 fps), status %d", mode, n, dt, Double(n) / dt, Double(n) / dt / 60, reader.status.rawValue))
