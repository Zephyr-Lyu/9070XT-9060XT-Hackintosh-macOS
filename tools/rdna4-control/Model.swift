// Model.swift - the app state: live samples every second, driver state every 5 s, the edited settings.
import Foundation
import SwiftUI
import AppKit

@MainActor
final class Model: ObservableObject {
    @Published var samples: [LiveSample] = []
    @Published var hotspot: Int? = nil
    @Published var fan: Int? = nil

    // in force (what the kernel driver reports for this boot)
    @Published var fanSettings = ""          // Navi48,FanSettings
    @Published var curveInForce: FanCurve? = nil
    @Published var zeroInForce: Bool? = nil  // true = fans may stop (Zero RPM on)
    @Published var limits = FanCurve.Limits()
    @Published var boostInForce = false
    @Published var idleFix = ""
    @Published var gfxMinInForce = ""
    @Published var kernelVersion = "?"
    @Published var metalVersion = "?"
    @Published var video = VideoStatus()     // read when the Video tab opens and on its Refresh button

    // saved for the next boot (NVRAM / guard file)
    @Published var curveSaved: FanCurve? = nil
    @Published var zeroSaved: Bool? = nil
    @Published var boostSaved = false
    @Published var gfxMinSaved: Int? = nil

    // edited in the window
    @Published var editCurve = FanCurve("56:30,66:37,76:46,84:62,90:85")!
    @Published var message: String? = nil
    @Published var busy = false

    private var timer: Timer?
    private var tick = 0
    let historySeconds = 600

    init() {
        let v = Driver.versions(); kernelVersion = v.kernel; metalVersion = v.metal
        refreshState()
        if let c = curveSaved ?? curveInForce { editCurve = c }
        sample()
        timer = Timer.scheduledTimer(withTimeInterval: 1, repeats: true) { [weak self] _ in
            Task { @MainActor in self?.sample() }
        }
    }

    func refreshVideo() { video = Driver.videoStatus() }

    func openYouTubeAV1Helper() { NSWorkspace.shared.open(Driver.youtubeAV1ScriptURL) }

    func sample() {
        if let r = Driver.readLive() {
            hotspot = r.hotspot; fan = r.fan
            samples.append(LiveSample(time: Date(), hotspotC: r.hotspot, fanRPM: r.fan))
            let cut = Date().addingTimeInterval(-Double(historySeconds))
            if let i = samples.firstIndex(where: { $0.time >= cut }), i > 0 { samples.removeFirst(i) }
        }
        tick += 1
        if tick % 5 == 0 { refreshState() }
    }

    func refreshState() {
        fanSettings = Driver.bringupProperty("Navi48,FanSettings") ?? ""
        // "zero 0, curve 56:30 66:37 76:46 84:62 90:85; IN FORCE; board limits found (temp 25..100 C, fan 30..100 %)"
        if let r = fanSettings.range(of: #"curve ([0-9: ]+);"#, options: .regularExpression) {
            let s = fanSettings[r].dropFirst(6).dropLast(1)
            curveInForce = FanCurve(String(s))
        } else { curveInForce = nil }
        if let r = fanSettings.range(of: #"zero (\d)"#, options: .regularExpression) { zeroInForce = fanSettings[r].hasSuffix("1") } else { zeroInForce = nil }
        if let r = fanSettings.range(of: #"temp (\d+)\.\.(\d+) C, fan (\d+)\.\.(\d+)"#, options: .regularExpression) {
            let nums = fanSettings[r].split(whereSeparator: { !$0.isNumber }).compactMap { Int($0) }
            // "board limits not found (temp 0..0 C, fan 0..0 %)" (seen on an RX 9060 XT): keep the defaults instead of an empty range
            if nums.count == 4, nums[1] > nums[0], nums[3] > nums[2] { limits = FanCurve.Limits(tempMin: nums[0], tempMax: nums[1], pwmMin: nums[2], pwmMax: nums[3]) }
        }
        boostInForce = (Driver.bringupProperty("Navi48,BusyBoost") ?? "").hasPrefix("on")
        let ix = Driver.bringupProperty("Navi48,IdleX") ?? ""
        idleFix = ix.hasPrefix("armed 0") || ix.isEmpty ? "off (the card stays at full clock on the desktop too)" : "on (the card rests when idle)"
        gfxMinInForce = Driver.bringupProperty("Navi48,GfxClockMinimum") ?? "?"

        curveSaved = Driver.nvram("navi48-fan-curve").flatMap { FanCurve($0) }
        zeroSaved = Driver.nvram("navi48-fan-zero").map { $0 != "0" }
        boostSaved = Driver.nvram("navi48-boost") == "2"
        gfxMinSaved = (try? String(contentsOfFile: "/usr/local/navi48/nb/always-gfxmin", encoding: .utf8)).flatMap { Int($0.trimmingCharacters(in: .whitespacesAndNewlines)) }
    }

    /// Settings saved but not in force yet (they need a restart).
    var pendingChanges: [String] {
        var out: [String] = []
        if curveSaved != curveInForce { out.append("Fan curve") }
        if let z = zeroSaved, z != zeroInForce { out.append("Fan stop") }
        if boostSaved != boostInForce { out.append("Busy boost") }
        if let g = gfxMinSaved {
            if !gfxMinInForce.hasPrefix("\(g) MHz") { out.append("GPU clock floor") }
        } else if gfxMinInForce.contains("MHz") { out.append("GPU clock floor") }
        return out
    }

    // ---- saving ----
    private func save(_ commands: [String], what: String) {
        busy = true; message = nil
        let err = Driver.runAsAdmin(commands, prompt: "RDNA4 Control will save: \(what) (takes effect after a restart).")
        busy = false
        refreshState()
        if let err { message = err.contains("-128") || err.lowercased().contains("cancel") ? "Cancelled, nothing changed." : "Could not save: \(err)" }
        else { message = "\(what) saved. It takes effect after a restart." }
    }

    func saveCurve() {
        guard editCurve.problem(limits) == nil else { return }
        save(["/usr/sbin/nvram navi48-fan-curve=\(editCurve.nvramValue)"], what: "Fan curve")
    }
    /// Safari's GPU path on / off (rc7l): at once, no restart; the installed guard helper makes or takes back the links.
    func setSafariGPU(_ on: Bool) {
        busy = true; message = nil
        let sw = Driver.safariSwitch, helper = Driver.safariHelper
        let cmds = (on ? ["/bin/rm -f \(sw)"] : ["/usr/bin/touch \(sw)", "/bin/chmod 644 \(sw)"]) + ["N48G_DIR=/usr/local/navi48/nb /bin/sh \(helper)"]
        let err = Driver.runAsAdmin(cmds, prompt: "RDNA4 Control will turn Safari's GPU path \(on ? "on" : "off").")
        busy = false
        refreshVideo()
        if let err { message = err.contains("-128") || err.lowercased().contains("cancel") ? "Cancelled, nothing changed." : "Could not change it: \(err)" }
        else { message = on ? (video.safariMetal ? "Safari uses the card again. Quit Safari and open it again." : "Turned on, but the link could not be made: see RDNA4 Report (safari.txt).")
                            : "Safari draws and decodes video in software now. Quit Safari and open it again." }
    }
    func saveAutomaticFan() { save(["/usr/sbin/nvram -d navi48-fan-curve"], what: "Automatic fan") }
    func saveZero(fansMayStop: Bool) { save(["/usr/sbin/nvram navi48-fan-zero=\(fansMayStop ? 1 : 0)"], what: "Fan stop setting") }
    func saveBoost(_ on: Bool) { save([on ? "/usr/sbin/nvram navi48-boost=2" : "/usr/sbin/nvram navi48-boost=0"], what: on ? "Busy boost (on)" : "Busy boost (off)") }
    func saveGfxMin(_ mhz: Int?) {
        if let mhz {
            guard (300...2000).contains(mhz) else { return }
            save(["/bin/echo \(mhz) > /usr/local/navi48/nb/always-gfxmin", "/usr/sbin/nvram navi48-gfxmin=\(mhz)"], what: "GPU clock floor (\(mhz) MHz)")
        } else {
            save(["/bin/rm -f /usr/local/navi48/nb/always-gfxmin", "/usr/sbin/nvram navi48-gfxmin=0"], what: "GPU clock floor (off)")
        }
    }
}
