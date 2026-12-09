// imgdiff a.png b.png -> mean / max absolute difference over RGB (0-255), and fraction of pixels differing by > 8.
import AppKit
func px(_ p: String) -> (Int, Int, [UInt8])? {
    guard let i = NSImage(contentsOfFile: p), let c = i.cgImage(forProposedRect: nil, context: nil, hints: nil) else { return nil }
    let w = c.width, h = c.height; var d = [UInt8](repeating: 0, count: w * h * 4)
    let ctx = CGContext(data: &d, width: w, height: h, bitsPerComponent: 8, bytesPerRow: w * 4, space: CGColorSpaceCreateDeviceRGB(), bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue)!
    ctx.draw(c, in: CGRect(x: 0, y: 0, width: w, height: h)); return (w, h, d)
}
let a = CommandLine.arguments
guard let (w1, h1, d1) = px(a[1]), let (w2, h2, d2) = px(a[2]) else { print("load failed"); exit(1) }
if w1 != w2 || h1 != h2 { print("size \(w1)x\(h1) vs \(w2)x\(h2)"); exit(1) }
var sum = 0.0, mx = 0, big = 0
for i in 0..<(w1*h1) { var pd = 0; for c in 0..<3 { let d = abs(Int(d1[i*4+c]) - Int(d2[i*4+c])); sum += Double(d); mx = max(mx, d); pd = max(pd, d) }; if pd > 8 { big += 1 } }
print(String(format: "%dx%d mean %.2f max %d  >8: %.2f%%", w1, h1, sum / Double(w1*h1*3), mx, 100.0 * Double(big) / Double(w1*h1)))
