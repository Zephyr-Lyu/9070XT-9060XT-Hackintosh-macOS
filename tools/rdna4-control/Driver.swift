// Driver.swift - what RDNA4 Control reads from and writes to the RDNA4 driver.
//
// Reads (no administrator rights needed):
//   - IOAccelerator "PerformanceStatistics": the GPU hot spot temperature and the fan speed (Accel 0.0.16 fills them every 2 s
//     from the thermal controller registers; reading them costs the GPU nothing).
//   - Navi48Bringup's registry properties: the fan setting in force, busy boost, idle fix, GFX clock minimum.
//   - NVRAM (IODeviceTree:/options): the settings saved for the next boot.
//   - Video: VideoToolbox's answer for hardware AV1 decode, the AV1 plug-in's Info.plist in /System/Library/Video/Plug-Ins,
//     the /Library/GPUBundles/Navi48Metal.bundle and Navi48VADriver.bundle symlinks that let Safari's GPU process load Metal and the
//     video driver, `csrutil authenticated-root status`.
// Writes (through macOS's own administrator dialog; this app never sees the password): only the driver's own NVRAM keys
//   navi48-fan-curve, navi48-fan-zero, navi48-boost, and the boot guard's file nb/always-gfxmin + navi48-gfxmin.
// Everything written takes effect at the next restart: the kernel driver applies fan and clock settings only at boot.
import Foundation
import IOKit
import CoreMedia
import VideoToolbox

struct LiveSample: Identifiable, Equatable {
    let id = UUID()
    let time: Date
    let hotspotC: Int
    let fanRPM: Int
}

enum Driver {
    // ---- live readings ----
    static func readLive() -> (hotspot: Int, fan: Int)? {
        var it: io_iterator_t = 0
        guard IOServiceGetMatchingServices(kIOMainPortDefault, IOServiceMatching("IOAccelerator"), &it) == KERN_SUCCESS else { return nil }
        defer { IOObjectRelease(it) }
        var svc = IOIteratorNext(it)
        while svc != 0 {
            defer { IOObjectRelease(svc); svc = IOIteratorNext(it) }
            guard let ps = IORegistryEntryCreateCFProperty(svc, "PerformanceStatistics" as CFString, kCFAllocatorDefault, 0)?.takeRetainedValue() as? [String: Any] else { continue }
            if let t = ps["Temperature(C)"] as? Int, let f = ps["Fan Speed(RPM)"] as? Int { return (t, f) }
        }
        return nil
    }

    // ---- kernel driver properties ----
    static func bringupProperty(_ key: String) -> String? {
        let svc = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("Navi48Bringup"))
        guard svc != 0 else { return nil }
        defer { IOObjectRelease(svc) }
        guard let v = IORegistryEntryCreateCFProperty(svc, key as CFString, kCFAllocatorDefault, 0)?.takeRetainedValue() else { return nil }
        if let s = v as? String { return s }
        if let n = v as? NSNumber { return n.stringValue }
        return String(describing: v)
    }

    // ---- NVRAM ----
    static func nvram(_ key: String) -> String? {
        let opts = IORegistryEntryFromPath(kIOMainPortDefault, "IODeviceTree:/options")
        guard opts != 0 else { return nil }
        defer { IOObjectRelease(opts) }
        guard let v = IORegistryEntryCreateCFProperty(opts, key as CFString, kCFAllocatorDefault, 0)?.takeRetainedValue() else { return nil }
        if let d = v as? Data { return String(decoding: d, as: UTF8.self).trimmingCharacters(in: CharacterSet(charactersIn: "\0").union(.whitespacesAndNewlines)) }
        if let s = v as? String { return s.trimmingCharacters(in: CharacterSet(charactersIn: "\0").union(.whitespacesAndNewlines)) }
        return nil
    }

    static func versions() -> (kernel: String, metal: String) {
        var kernel = "?"
        let p = Process(); p.executableURL = URL(fileURLWithPath: "/usr/sbin/kextstat"); p.arguments = ["-l", "-b", "com.navi48.bringup"]
        let pipe = Pipe(); p.standardOutput = pipe; p.standardError = FileHandle.nullDevice
        if (try? p.run()) != nil {
            p.waitUntilExit()
            let out = String(decoding: pipe.fileHandleForReading.readDataToEndOfFile(), as: UTF8.self)
            if let r = out.range(of: #"\((\d+\.\d+\.\d+)\)"#, options: .regularExpression) { kernel = String(out[r]).trimmingCharacters(in: CharacterSet(charactersIn: "()")) }
        }
        let plist = NSDictionary(contentsOfFile: "/Library/GPUBundles/Navi48Metal.bundle/Contents/Info.plist")
        let metal = (plist?["CFBundleVersion"] as? String) ?? "?"
        return (kernel, metal)
    }

    // ---- writing (administrator dialog) ----
    /// Runs the shell commands as root through macOS's administrator dialog. Returns nil on success, else the error text.
    static func runAsAdmin(_ commands: [String], prompt: String) -> String? {
        let script = (commands + ["/usr/sbin/nvram -s 2>/dev/null", "/bin/sync"]).joined(separator: " && ")
        let escaped = script.replacingOccurrences(of: "\\", with: "\\\\").replacingOccurrences(of: "\"", with: "\\\"")
        let p = prompt.replacingOccurrences(of: "\"", with: "'")
        let source = "do shell script \"\(escaped)\" with administrator privileges with prompt \"\(p)\""
        var err: NSDictionary?
        guard let s = NSAppleScript(source: source) else { return "Could not create the AppleScript" }
        _ = s.executeAndReturnError(&err)
        if let err { return (err[NSAppleScript.errorMessage] as? String) ?? "\(err)" }
        return nil
    }

    static func restart() {
        var err: NSDictionary?
        NSAppleScript(source: "tell application \"System Events\" to restart")?.executeAndReturnError(&err)
    }

    // ---- video (read only) ----
    static let av1PluginPath = "/System/Library/Video/Plug-Ins/Navi48AV1Decoder.bundle"
    static let metalLinkPath = "/Library/GPUBundles/Navi48Metal.bundle"
    static let metalRealPath = "/Library/GPUBundles/.Navi48Metal.bundle.real"   // the installer keeps the real folder here
    static let vaDriverLinkPath = "/Library/GPUBundles/Navi48VADriver.bundle"
    static let vaDriverRealPath = "/Library/GPUBundles/.Navi48VADriver.bundle.real"
    static let systemExtensionsDir = "/System/Library/Extensions/"
    static let safariDir = "/System/Library/CoreServices/CoreTypes.bundle/Contents/Library/RDNA4/"   // rc7l: Safari's GPU path (Data volume)
    static let safariSwitch = "/usr/local/navi48/nb/no-safari-gpu"
    static let safariHelper = "/usr/local/navi48/nb/gpubundle-links.sh"
    static let youtubeAV1ScriptURL = URL(string: "https://raw.githubusercontent.com/ekremx25/9070XT-9060XT-Hackintosh-macOS/main/tools/youtube-av1/youtube-prefer-av1.user.js")!

    private static func bundleVersion(_ bundle: String) -> String? {
        guard let p = NSDictionary(contentsOfFile: bundle + "/Contents/Info.plist") else { return nil }
        return p["CFBundleVersion"] as? String
    }

    static func videoStatus() -> VideoStatus {
        var s = VideoStatus()
        s.hardwareAV1 = VTIsHardwareDecodeSupported(kCMVideoCodecType_AV1)

        if let p = NSDictionary(contentsOfFile: av1PluginPath + "/Contents/Info.plist") {
            let short = p["CFBundleShortVersionString"] as? String, build = p["CFBundleVersion"] as? String
            s.av1Plugin = [short, build.map { "(\($0))" }].compactMap { $0 }.joined(separator: " ")
            if s.av1Plugin?.isEmpty ?? true { s.av1Plugin = L("sürümü okunamadı", "version unreadable") }
        }

        s.safariSwitchedOff = FileManager.default.fileExists(atPath: safariSwitch)
        s.safariHelperThere = FileManager.default.fileExists(atPath: safariHelper)
        let out = run("/usr/bin/csrutil", ["authenticated-root", "status"]).lowercased()
        s.authRootDisabled = out.contains("disabled") ? true : out.contains("enabled") ? false : nil

        (s.safariMetal, s.safariReason) = safariLink(name: "Navi48Metal", link: metalLinkPath, real: metalRealPath,
                                                     what: L("Metal sürücüsü", "Metal driver"), without: L("Safari yazılımla çizer", "Safari draws in software"))
        (s.safariVideo, s.safariVideoReason) = safariLink(name: "Navi48VADriver", link: vaDriverLinkPath, real: vaDriverRealPath,
                                                          what: L("Video sürücüsü", "Video driver"), without: L("Safari H.264 / HEVC'yi yazılımla çözer", "Safari decodes H.264 / HEVC in software"))
        return s
    }

    // Safari's GPU process maps code only from a few system places (/System/Library/CoreServices, /System/Library/Extensions, ...):
    // the GPUBundles entry must be a symlink to the bundle's second name there (rc7l: hard links under the CoreTypes firmlink; before:
    // a copy on the system volume), with the same code as the real folder. Same rule for Metal and the video driver.
    private static func safariLink(name: String, link: String, real: String, what: String, without: String) -> (Bool, String) {
        let fm = FileManager.default
        if let dest = try? fm.destinationOfSymbolicLink(atPath: link) {
            let place = dest.hasPrefix(safariDir) ? L("Safari yolu", "Safari path") : dest.hasPrefix(systemExtensionsDir) ? L("eski sistem kopyası", "older system copy") : ""
            if place.isEmpty { return (false, L("bağlantı Safari'nin yükleyemediği bir yeri gösteriyor (\(dest))", "the link points where Safari cannot load from (\(dest))")) }
            guard let sysV = bundleVersion(dest) else { return (false, L("bağlantının gösterdiği \(dest) yok", "\(dest) (the link target) is missing")) }
            guard let realV = bundleVersion(real) else { return (false, L("asıl klasör \(real) yok", "the real folder \(real) is missing")) }
            if sysV == realV { return (true, "\(name) \(sysV), \(place)") }
            return (false, L("\(place) \(sysV), sürücü \(realV): eski (Safari yolunu yeniden yap)", "\(place) \(sysV), driver \(realV): old (make Safari's path again)"))
        }
        if fm.fileExists(atPath: link) {
            return (false, L("\(name).bundle normal klasör, Safari'nin GPU işlemi onu yükleyemiyor (\(without))", "\(name).bundle is a plain folder, Safari's GPU process cannot load it (\(without))"))
        }
        return (false, L("\(what) (\(link)) bulunamadı", "\(what) (\(link)) not found"))
    }

    private static func run(_ tool: String, _ args: [String]) -> String {
        let p = Process(); p.executableURL = URL(fileURLWithPath: tool); p.arguments = args
        let pipe = Pipe(); p.standardOutput = pipe; p.standardError = pipe
        guard (try? p.run()) != nil else { return "" }
        let data = pipe.fileHandleForReading.readDataToEndOfFile()
        p.waitUntilExit()
        return String(decoding: data, as: UTF8.self)
    }
}

struct VideoStatus: Equatable {
    var hardwareAV1 = false
    var av1Plugin: String? = nil          // version text; nil = not installed
    var authRootDisabled: Bool? = nil     // nil = csrutil gave no answer
    var safariMetal = false
    var safariReason = ""
    var safariVideo = false               // Navi48VADriver link for Safari (H.264 / HEVC in Safari's GPU process)
    var safariVideoReason = ""
    var safariSwitchedOff = false         // nb/no-safari-gpu
    var safariHelperThere = false         // nb/gpubundle-links.sh (installed by rc7l and later)
}

// ---- the fan curve and the kernel's rules for it (n48_fan_pure.h) ----
struct FanPoint: Equatable { var temp: Int; var pwm: Int }

struct FanCurve: Equatable {
    var points: [FanPoint]          // exactly five, hot spot C : fan %

    static let pointCount = 5
    var nvramValue: String { points.map { "\($0.temp):\($0.pwm)" }.joined(separator: ",") }

    init(points: [FanPoint]) { self.points = points }
    init?(_ s: String) {
        let parts = s.replacingOccurrences(of: " ", with: ",").split(separator: ",").filter { !$0.isEmpty }
        guard parts.count == Self.pointCount else { return nil }
        var pts: [FanPoint] = []
        for p in parts {
            let tp = p.split(separator: ":"); guard tp.count == 2, let t = Int(tp[0]), let f = Int(tp[1]) else { return nil }
            pts.append(FanPoint(temp: t, pwm: f))
        }
        points = pts
    }

    struct Limits { var tempMin = 25, tempMax = 100, pwmMin = 30, pwmMax = 100 }

    /// The same checks the kernel makes before it uploads a curve (it checks again at boot against the board's own limits).
    func problem(_ l: Limits) -> String? {
        guard points.count == Self.pointCount else { return "The curve must have exactly 5 points." }
        for (i, p) in points.enumerated() {
            if p.temp < l.tempMin || p.temp > l.tempMax { return "Point \(i + 1): temperature must be between \(l.tempMin) and \(l.tempMax) °C." }
            if p.pwm < l.pwmMin || p.pwm > l.pwmMax { return "Point \(i + 1): fan must be between \(l.pwmMin) and \(l.pwmMax) %." }
            if i > 0 && p.temp <= points[i - 1].temp { return "Point \(i + 1): temperature must be higher than the previous point." }
            if i > 0 && p.pwm < points[i - 1].pwm { return "Point \(i + 1): fan cannot be lower than the previous point." }
        }
        if points[4].pwm < 50 { return "The last point must be at least 50 % (driver safety rule)." }
        if points[4].temp > 95 { return "The last point can be at most 95 °C (driver safety rule)." }
        return nil
    }

    /// Fan % the curve asks for at a temperature (linear between points, flat outside), for the live marker.
    func pwm(at t: Double) -> Double {
        guard let f = points.first, let l = points.last else { return 0 }
        if t <= Double(f.temp) { return Double(f.pwm) }
        if t >= Double(l.temp) { return Double(l.pwm) }
        for i in 1..<points.count where t <= Double(points[i].temp) {
            let a = points[i - 1], b = points[i]
            return Double(a.pwm) + (t - Double(a.temp)) / Double(b.temp - a.temp) * Double(b.pwm - a.pwm)
        }
        return Double(l.pwm)
    }

    static let presets: [(name: String, curve: FanCurve?, note: String)] = [
        ("Quiet", FanCurve("56:30,66:37,76:46,82:54,86:60"), "Old quiet curve: fan at most 60 % (~2400 rpm). Can go above 90 °C in games."),
        ("Balanced", FanCurve("56:30,66:37,76:46,84:62,90:85"), "Quiet on the desktop, the fan speeds up above 84 °C. Recommended."),
        ("Cool", FanCurve("40:35,55:50,65:65,75:80,85:100"), "The card stays cool, more fan noise."),
        ("Automatic", nil, "The card's own curve (the driver loads no curve)."),
    ]
}
