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
//   navi48-fan-curve, navi48-fan-zero, navi48-boost, navi48-tune + navi48-tune-run, navi48-profiles + navi48-profiles-run, and the boot guard's file nb/always-gfxmin + navi48-gfxmin.
// The busy boost and the apps' profiles (Profiles.swift) change while the system runs; everything else takes effect at the next restart.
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
    /// "Radeon RX 9070 XT": the name the driver gives the card for Metal.
    static let cardName: String = {
        let svc = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("Navi48MetalNub"))
        guard svc != 0 else { return "–" }
        defer { IOObjectRelease(svc) }
        let name = IORegistryEntryCreateCFProperty(svc, "model" as CFString, kCFAllocatorDefault, 0)?.takeRetainedValue() as? String ?? "–"
        return name.replacingOccurrences(of: "AMD ", with: "")
    }()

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

    // ---- settings changed while the system runs (kernel driver 0.1.199, Navi48BringupLive.inc; "stats" 0.1.200) ----
    /// Tells the driver WHICH saved setting to take now ("tune", "fan", "boost"), or "stats" for one reading of the card. No value goes with it: the driver reads the saved one from NVRAM.
    static func applyLive(_ name: String) -> Bool {
        let svc = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("Navi48Bringup"))
        guard svc != 0 else { return false }
        defer { IOObjectRelease(svc) }
        return IORegistryEntrySetCFProperty(svc, "Navi48,Apply" as CFString, name as CFString) == KERN_SUCCESS
    }
    static func cardStats() -> CardStats? {
        let svc = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("Navi48Bringup"))
        if svc != 0 {
            defer { IOObjectRelease(svc) }
            if let d = IORegistryEntryCreateCFProperty(svc, "Navi48,Stats" as CFString, kCFAllocatorDefault, 0)?.takeRetainedValue() as? [String: Any] {
                let s = CardStats(d)
                if s.ok { return s }
                guard var all = performanceStatistics() else { return s }      // RX 9060 XT: the values are there
                all.merge(d) { _, asked in asked }
                all["Status"] = "read"
                return CardStats(all)
            }
        }
        return performanceStatistics().map { CardStats($0) }
    }
    /// Only a dictionary with the full readings (RX 9060 XT): the RX 9070 XT's has the hot spot and the fan alone.
    private static func performanceStatistics() -> [String: Any]? {
        var it: io_iterator_t = 0
        guard IOServiceGetMatchingServices(kIOMainPortDefault, IOServiceMatching("Navi48Accelerator"), &it) == KERN_SUCCESS else { return nil }
        defer { IOObjectRelease(it) }
        let svc = IOIteratorNext(it)
        guard svc != 0 else { return nil }
        defer { IOObjectRelease(svc) }
        guard let d = IORegistryEntryCreateCFProperty(svc, "PerformanceStatistics" as CFString, kCFAllocatorDefault, 0)?.takeRetainedValue() as? [String: Any],
              d["Core Clock(MHz)"] != nil else { return nil }
        return d
    }
    static func liveAnswer() -> LiveAnswer? { bringupProperty("Navi48,Live").flatMap { LiveAnswer($0) } }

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
        let p = prompt.replacingOccurrences(of: "\\", with: "/").replacingOccurrences(of: "\"", with: "'")      // no character of a text may end the string in the script
        let source = "do shell script \"\(escaped)\" with administrator privileges with prompt \"\(p)\""
        var err: NSDictionary?
        guard let s = NSAppleScript(source: source) else { return "Could not create the AppleScript" }
        _ = s.executeAndReturnError(&err)
        if let err {
            if (err[NSAppleScript.errorNumber] as? Int) == -128 { return "-128" }      // cancelled: the message itself is in the language of macOS
            return (err[NSAppleScript.errorMessage] as? String) ?? "\(err)"
        }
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

    static func applyAudioTarget() -> Bool {
        let svc = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("Navi48Audio"))
        guard svc != 0 else { return false }
        defer { IOObjectRelease(svc) }
        return IORegistryEntrySetCFProperty(svc, "Navi48AudioApply" as CFString, "target" as CFString) == KERN_SUCCESS
    }

    static func normalizeAudioTarget(_ raw: String?) -> String {
        guard let t = raw?.trimmingCharacters(in: CharacterSet(charactersIn: "\0").union(.whitespacesAndNewlines)).lowercased(),
              !t.isEmpty else { return "auto" }
        if t == "auto" || t == "-1" { return "auto" }
        if ["0", "1", "2", "3"].contains(t) { return t }
        return "auto"
    }

    static func audioStatus() -> AudioStatus {
        let svc = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("Navi48Audio"))
        guard svc != 0 else { return AudioStatus() }
        defer { IOObjectRelease(svc) }
        var s = AudioStatus()
        s.installed = true
        if let v = IORegistryEntryCreateCFProperty(svc, "Navi48AudioState" as CFString, kCFAllocatorDefault, 0)?.takeRetainedValue() as? String {
            s.state = v
        }
        if let v = IORegistryEntryCreateCFProperty(svc, "Navi48AudioActive" as CFString, kCFAllocatorDefault, 0)?.takeRetainedValue() {
            s.activeEncoder = (v as? Int) ?? (v as? NSNumber)?.intValue ?? -1
        }
        let savedProp = IORegistryEntryCreateCFProperty(svc, "Navi48AudioSaved" as CFString, kCFAllocatorDefault, 0)?.takeRetainedValue() as? String
        if let nv = nvram("navi48-audio-target") {
            s.savedTarget = normalizeAudioTarget(nv)
        } else if let savedProp {
            s.savedTarget = normalizeAudioTarget(savedProp)
        } else {
            s.savedTarget = "auto"
        }
        if let arr = IORegistryEntryCreateCFProperty(svc, "Navi48AudioTargets" as CFString, kCFAllocatorDefault, 0)?.takeRetainedValue() as? [[String: Any]] {
            var list: [AudioTarget] = []
            for d in arr {
                guard let enc = (d["encoder"] as? Int) ?? (d["encoder"] as? NSNumber)?.intValue, (0...3).contains(enc) else { continue }
                let kind = (d["kind"] as? String ?? "").lowercased()
                let role = (d["role"] as? String ?? "").lowercased()
                let name = (d["name"] as? String ?? "").trimmingCharacters(in: .whitespacesAndNewlines)
                let active = (d["active"] as? Bool) ?? ((d["active"] as? NSNumber)?.boolValue ?? false)
                let dviOnly = (d["dviOnly"] as? Bool) ?? ((d["dviOnly"] as? NSNumber)?.boolValue ?? false)
                let edidAudio = (d["edidAudio"] as? Bool) ?? ((d["edidAudio"] as? NSNumber)?.boolValue ?? false)
                list.append(AudioTarget(encoder: enc, kind: kind, role: role, name: name, active: active, dviOnly: dviOnly, edidAudio: edidAudio))
            }
            s.targets = list.sorted { $0.encoder < $1.encoder }
        }
        return s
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

// "Navi48,Live": "<number> <word>: ..." ("7 applied: undervolt (read back)", "8 waiting: the video engine is in use")
struct LiveAnswer: Equatable {
    var number = 0
    var word = ""        // ready, applied, waiting, refused, rejected, not now, failed
    var detail = ""
    init?(_ s: String) {
        guard let sp = s.firstIndex(of: " "), let n = Int(s[..<sp]) else { return nil }
        let rest = s[s.index(after: sp)...]
        guard let c = rest.firstIndex(of: ":") else { return nil }
        number = n; word = String(rest[..<c]); detail = rest[rest.index(after: c)...].trimmingCharacters(in: .whitespaces)
    }
}

// ---- busy boost (kernel n48_boost_pure.h): the NVRAM value is the mode ----
enum BoostMode: Int, CaseIterable, Identifiable {
    case off = 0, smart = 3, always = 2
    var id: Int { rawValue }
    var name: String { self == .off ? T("Off") : self == .smart ? T("Smart") : T("Always") }
}

// ---- the OC settings (kernel n48_tune_pure.h). The kernel checks everything again against the card's own limits. ----
struct Tune: Equatable {
    var uvMv = 0          // mV below stock
    var pptCut = 0        // % below the card's own power limit; negative = above it (kernel 0.1.201)
    var clkCut = 0        // MHz the highest GPU clock is below stock (kernel 0.1.200); negative = above it (0.1.201)
    var memUp = 0         // MHz the highest memory clock is above stock, in the firmware's units: 1 is 2 MHz of what the page shows (0.1.201, at a start only)
    var isStock: Bool { self == Tune() }
    var nvramValue: String {
        func part(_ cut: Int) -> String { cut < 0 ? "+\(-cut)" : "\(cut)" }
        var s = "\(uvMv):\(part(pptCut))"
        if clkCut != 0 || memUp != 0 { s += ":\(part(clkCut))" }
        if memUp != 0 { s += ":\(memUp)" }
        return s
    }
    static func signed(_ v: Int) -> String { v < 0 ? "−\(-v)" : v > 0 ? "+\(v)" : "0" }
    var text: String {
        if isStock { return T("stock") }
        var parts: [String] = []
        if uvMv != 0 { parts.append("−\(uvMv) mV") }
        if pptCut != 0 { parts.append(T("power {0} %", Tune.signed(-pptCut))) }
        if clkCut != 0 { parts.append(T("clock {0} MHz", Tune.signed(-clkCut))) }
        if memUp != 0 { parts.append("VRAM +\(2 * memUp) MHz") }
        return parts.joined(separator: ", ")
    }

    init(uvMv: Int = 0, pptCut: Int = 0, clkCut: Int = 0, memUp: Int = 0) { self.uvMv = uvMv; self.pptCut = pptCut; self.clkCut = clkCut; self.memUp = memUp }
    init?(_ s: String) {
        let p = s.split(separator: ":", omittingEmptySubsequences: false).map { String($0) }
        guard (2...4).contains(p.count) else { return nil }
        func cut(_ t: String) -> Int? { t.hasPrefix("+") ? Int(t.dropFirst()).map { -$0 } : Int(t) }
        guard let a = Int(p[0]), let b = cut(p[1]), let c = p.count > 2 ? cut(p[2]) : 0, let d = p.count > 3 ? Int(p[3]) : 0,
              (0...999).contains(a), (-999...999).contains(b), (-999...999).contains(c), (0...999).contains(d) else { return nil }
        uvMv = a; pptCut = b; clkCut = c; memUp = d
    }
    static var presets: [(name: String, tune: Tune, note: String)] { [      // read again for every use: the language can change
        (T("Stock"), Tune(), T("The card's own voltage, power limit and clocks.")),
        (T("Eco"), Tune(uvMv: 50, pptCut: 15), T("−50 mV, power −15 %. Clearly less power and noise, a few FPS less in heavy games.")),
        (T("Medium"), Tune(uvMv: 50, pptCut: 5), T("−50 mV, power −5 %. Cooler; test it with your heaviest game for an hour.")),
        (T("Mild"), Tune(uvMv: 30), T("−30 mV. Start here: most cards should run it.")),
        (T("Turbo"), Tune(uvMv: 30, pptCut: -10, clkCut: -100), T("−30 mV, power +10 %, clock +100 MHz. More FPS where the power limit holds the card back; hotter and louder.")),
    ] }
}

/// The part of them the card takes only while it starts: every profile keeps its own set, one set is saved for the driver.
struct CardSet: Codable, Equatable { var uvMv = 0, clkCut = 0, memUp = 0 }
extension Tune {
    var card: CardSet { CardSet(uvMv: uvMv, clkCut: clkCut, memUp: memUp) }
    func with(_ c: CardSet) -> Tune { Tune(uvMv: c.uvMv, pptCut: pptCut, clkCut: c.clkCut, memUp: c.memUp) }
}

// "Navi48,Tune" (0.1.201): "voltage -50 mV, power +10 %, clock +100 MHz, memory +40 MHz; IN FORCE; limits found (voltage -120..0 mV, power -30..10 %,
// clock -500..300 MHz, memory 0..141 MHz over 1259 MHz, board 304 W)". Older kernels: without the memory, with reductions only ("power 0..30 %").
struct TuneState: Equatable {
    var known = false            // the kernel driver has the feature (0.1.198 or newer)
    var inForce = Tune()
    var status = ""              // the driver's own words when a request is not in force
    var held = false
    var maxUv = 0, maxCut = 0, maxClk = 0           // downwards
    var pptUp = 0, clkUp = 0, memRoom = 0           // upwards (0.1.201)
    var memStock = 0             // the highest memory clock of the card in the firmware's units, 0 = not known
    var memoryMissed = false     // the higher memory clock of this start was not reached
    var watts = 0                // the card's own power limit, 0 = not known
    init() {}
    init(_ line: String?) {
        guard let line, !line.isEmpty else { return }
        known = true
        let parts = line.components(separatedBy: "; ")
        guard parts.count == 3 else { status = line; return }
        func numbers(_ s: String) -> [Int] {
            var out: [Int] = [], sign = 1, value: Int? = nil
            for ch in s {
                if let d = ch.wholeNumberValue, ch.isASCII { value = (value ?? 0) * 10 + d; continue }
                if let v = value { out.append(sign * v); value = nil }
                sign = ch == "-" ? -1 : 1
            }
            if let v = value { out.append(sign * v) }
            return out
        }
        if parts[1] == "IN FORCE" {
            let n = numbers(parts[0])
            if n.count >= 2 { inForce = Tune(uvMv: -n[0], pptCut: -n[1], clkCut: n.count > 2 ? -n[2] : 0, memUp: n.count > 3 ? n[3] : 0) }
            memoryMissed = parts[0].contains("not reached")
        } else if parts[1] != "no tuning" || parts[0] == "setting malformed" { status = parts[1] == "no tuning" ? parts[0] : parts[1] }
        held = parts[1].hasPrefix("held")
        let l = numbers(parts[2])
        if l.count == 4 || l.count == 7 { maxUv = l[1]; maxCut = l[3] }
        if l.count == 7 { maxClk = l[5]; watts = l[6] }
        if l.count == 10 { maxUv = -l[0]; maxCut = -l[2]; pptUp = l[3]; maxClk = -l[4]; clkUp = l[5]; memRoom = l[7]; memStock = l[8]; watts = l[9] }
        // The driver reads the card's limits only when a fan or tuning setting is saved: offer its own floor, it checks the value at the next start.
        if parts[2].hasPrefix("limits not read") { maxUv = 120; maxCut = 30 }
    }
    /// Inside what this card and this driver allow.
    func allows(_ t: Tune) -> Bool {
        (0...max(maxUv, 0)).contains(t.uvMv) && (-max(pptUp, 0)...max(maxCut, 0)).contains(t.pptCut) && (-max(clkUp, 0)...max(maxClk, 0)).contains(t.clkCut) && (0...max(memRoom, 0)).contains(t.memUp)
    }
}

// ---- the card's readings for the OC page: "Navi48,Stats" (kernel 0.1.200, on request) or, on an RX 9060 XT, PerformanceStatistics (the same keys) ----
struct CardStats: Equatable {
    var reading = 0
    var ok = false
    var status = ""
    var coreMHz: Int?, targetMHz: Int?, memMHz: Int?, millivolts: Int?, watts: Int?, usage: Int?, edge: Int?, hotspot: Int?, memory: Int?
    var vramUsed: Double?, vramTotal: Double?       // bytes
    var throttling: [String] = []
    init(_ d: [String: Any]) {
        func n(_ k: String) -> Int? { (d[k] as? NSNumber)?.intValue }
        reading = n("Reading") ?? 0
        status = d["Status"] as? String ?? "read"
        ok = status == "read"
        coreMHz = n("Core Clock(MHz)"); targetMHz = n("GFX Target Clock(MHz)"); memMHz = n("UCLK(MHz)").map { 2 * $0 } ?? n("Memory Clock(MHz)"); millivolts = n("Core Voltage(mV)")
        watts = n("Socket Power(W)") ?? n("Total Power(W)"); usage = n("GPU Activity(%)")
        edge = n("Edge Temperature(C)"); hotspot = n("Hot Spot Temperature(C)"); memory = n("Memory Temperature(C)")
        if let u = (d["vramUsedBytes"] as? NSNumber)?.doubleValue, let f = (d["vramFreeBytes"] as? NSNumber)?.doubleValue, u + f > 0 { vramUsed = u; vramTotal = u + f }
        throttling = d.keys.filter { $0.hasSuffix(" Throttling(%)") && (n($0) ?? 0) > 0 }.map { String($0.dropLast(" Throttling(%)".count)) }.sorted()
    }
}
struct PowerSample: Identifiable { let id = UUID(); let time: Date; let watts: Int; let hotspot: Int; let mhz: Int }
/// One line's point of the OC page's chart.
struct PowerPoint: Identifiable {
    let id: String; let time: Date; let value: Double; let series: String
    static func all(_ samples: [PowerSample]) -> [PowerPoint] {
        var out: [PowerPoint] = []
        for s in samples {
            let k = s.id.uuidString
            out.append(PowerPoint(id: k + "w", time: s.time, value: Double(s.watts), series: "Power (W)"))
            out.append(PowerPoint(id: k + "t", time: s.time, value: Double(s.hotspot), series: "Hot spot (°C)"))
            out.append(PowerPoint(id: k + "c", time: s.time, value: Double(s.mhz) / 10, series: "Core clock (MHz ÷ 10)"))
        }
        return out
    }
}

struct AudioTarget: Identifiable, Equatable {
    var id: Int { encoder }
    let encoder: Int
    let kind: String          // "dp" or "hdmi"
    let role: String          // "main", "second", "third"
    let name: String
    let active: Bool
    let dviOnly: Bool
    let edidAudio: Bool
}

struct AudioStatus: Equatable {
    var installed = false
    var state = ""
    var activeEncoder = -1
    var savedTarget = "auto"
    var targets: [AudioTarget] = []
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
        guard points.count == Self.pointCount else { return T("The curve must have exactly 5 points.") }
        for (i, p) in points.enumerated() {
            if p.temp < l.tempMin || p.temp > l.tempMax { return T("Point {0}: temperature must be between {1} and {2} °C.", i + 1, l.tempMin, l.tempMax) }
            if p.pwm < l.pwmMin || p.pwm > l.pwmMax { return T("Point {0}: fan must be between {1} and {2} %.", i + 1, l.pwmMin, l.pwmMax) }
            if i > 0 && p.temp <= points[i - 1].temp { return T("Point {0}: temperature must be higher than the previous point.", i + 1) }
            if i > 0 && p.pwm < points[i - 1].pwm { return T("Point {0}: fan cannot be lower than the previous point.", i + 1) }
        }
        if points[4].pwm < 50 { return T("The last point must be at least 50 % (driver safety rule).") }
        if points[4].temp > 95 { return T("The last point can be at most 95 °C (driver safety rule).") }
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

    static var presets: [(name: String, curve: FanCurve, note: String)] { [
        (T("Quiet"), FanCurve("56:30,66:37,76:46,82:54,86:60")!, T("Old quiet curve: fan at most 60 % (~2400 rpm). Can go above 90 °C in games.")),
        (T("Balanced"), FanCurve("56:30,66:37,76:46,84:62,90:85")!, T("Quiet on the desktop, the fan speeds up above 84 °C. Recommended.")),
        (T("Cool"), FanCurve("40:35,55:50,65:65,75:80,85:100")!, T("The card stays cool, more fan noise.")),
    ] }
}
