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
    @Published var boostInForce = BoostMode.off
    @Published var tune = TuneState()
    @Published var idleFix = ""
    @Published var gfxMinInForce = ""
    @Published var kernelVersion = "?"
    @Published var metalVersion = "?"
    @Published var video = VideoStatus()     // read when the Video tab opens and on its Refresh button
    @Published var audio = AudioStatus()
    @Published var editAudioTarget = "auto"

    // saved for the next boot (NVRAM / guard file)
    @Published var curveSaved: FanCurve? = nil
    @Published var zeroSaved: Bool? = nil
    @Published var boostSaved = BoostMode.off
    @Published var tuneSaved = Tune()
    @Published var gfxMinSaved: Int? = nil

    // edited in the window
    @Published var editCurve = FanCurve("56:30,66:37,76:46,84:62,90:85")!
    @Published var editTune = Tune()
    @Published var editGfxMin: Int? = nil    // nil = no floor
    @Published var startID = UserDefaults.standard.string(forKey: "startProfile").flatMap { UUID(uuidString: $0) }      // the profile whose start settings are saved, nil = Default
    @Published var editStart: UUID? = nil
    private var storedDefault = UserDefaults.standard.data(forKey: "defaultCard").flatMap { try? JSONDecoder().decode(CardSet.self, from: $0) }
    @Published var fanOwn: Bool? = nil       // the fan mode just chosen (true = a curve), nil = as saved
    nonisolated static let gfxFloor = 300...2000
    @Published var message: String? = nil
    @Published var busy = false
    @Published var language = AppLanguage.chosen { didSet { AppLanguage.chosen = language; message = nil; refreshState() } }      // nil = as macOS
    @Published var live = false              // the driver answers "Navi48,Live": the busy boost changes and the card is read while the system runs (0.1.199)
    // the OC page: the card is asked for a reading only while that page is open
    @Published var stats: CardStats? = nil
    @Published var power: [PowerSample] = []
    var statsWanted: Set<String> = []      // who shows the card's readings now: the OC page, the menu bar panel
    private var statsAt = Date.distantPast, askedAt = Date.distantPast
    private var refused = false            // the last reading was turned down
    private var activity: NSObjectProtocol?
    // what the menu bar shows (MenuBar.swift)
    @Published var bar = BarItem.read(UserDefaults.standard.string(forKey: "menuBar")) { didSet { UserDefaults.standard.set(BarItem.text(bar), forKey: "menuBar"); stayAwake() } }
    @Published var usage: [Int] = []       // the last readings, for the graph
    @Published var page = UserDefaults.standard.string(forKey: "page") ?? "monitor" { didSet { UserDefaults.standard.set(page, forKey: "page") } }      // the window's page
    @Published var charts = false          // the OC page's history
    func inBar(_ k: BarItem.Kind) -> Bool { bar.contains { $0.kind == k && $0.shown } }
    func toggleBar(_ k: BarItem.Kind) { if let i = bar.firstIndex(where: { $0.kind == k }) { bar[i].shown.toggle() } }
    private var waiting: (number: Int, what: String)? = nil      // a change the driver holds until the card is free

    private var timer: Timer?
    private var tick = 0
    let historySeconds = 600

    init() {
        let v = Driver.versions(); kernelVersion = v.kernel; metalVersion = v.metal
        refreshState()
        if let c = curveSaved ?? curveInForce { editCurve = c }
        revertOC()
        stayAwake()
        sample()
        timer = Timer.scheduledTimer(withTimeInterval: 1, repeats: true) { [weak self] _ in
            Task { @MainActor in self?.sample() }
        }
    }

    /// Behind a game in full screen macOS slows down the timers of an app without a window (App Nap): the menu bar would stand still.
    private func stayAwake() {
        let on = bar.contains { $0.shown && $0.kind != .profile }
        if on, activity == nil { activity = ProcessInfo.processInfo.beginActivity(options: .userInitiatedAllowingIdleSystemSleep, reason: "readings in the menu bar") }
        else if !on, let a = activity { ProcessInfo.processInfo.endActivity(a); activity = nil }
    }
    func refreshVideo() { video = Driver.videoStatus(); refreshAudio() }
    func refreshAudio() {
        let next = Driver.audioStatus()
        audio = next
        editAudioTarget = next.savedTarget
    }

    func saveAudioTarget(_ target: String) {
        guard target == "auto" || ["0", "1", "2", "3"].contains(target) else {
            message = T("Invalid monitor sound output target.")
            return
        }
        let cmds = target == "auto"
            ? ["( /usr/sbin/nvram -d navi48-audio-target 2>/dev/null || /usr/bin/true )"]
            : ["/usr/sbin/nvram navi48-audio-target=\(target)"]
        let label = target == "auto" ? T("Auto") : T("Encoder {0}", target)
        busy = true; message = nil
        let err = Driver.runAsAdmin(cmds, prompt: T("RDNA4 Control will save the monitor sound output target ({0}).", label))
        busy = false
        if let err {
            message = err.contains("-128") || err.lowercased().contains("cancel") ? T("Cancelled, nothing changed.") : T("Could not save: {0}", err)
            refreshAudio()
            return
        }
        let applied = Driver.applyAudioTarget()
        message = applied
            ? T("Monitor sound output saved. Switching now…")
            : T("Monitor sound output saved. It takes effect after a restart.")
        refreshAudio()
        Task { @MainActor [weak self] in
            try? await Task.sleep(nanoseconds: 600_000_000)
            self?.refreshAudio()
            try? await Task.sleep(nanoseconds: 1_900_000_000)
            self?.refreshAudio()
        }
    }

    func openYouTubeAV1Helper() { NSWorkspace.shared.open(Driver.youtubeAV1ScriptURL) }

    func sample() {
        if let r = Driver.readLive() {
            hotspot = r.hotspot; fan = r.fan
            samples.append(LiveSample(time: Date(), hotspotC: r.hotspot, fanRPM: r.fan))
            let cut = Date().addingTimeInterval(-Double(historySeconds))
            if let i = samples.firstIndex(where: { $0.time >= cut }), i > 0 { samples.removeFirst(i) }
        }
        tick += 1
        if !statsWanted.isEmpty { sampleStats(every: 2) } else if bar.contains(where: { $0.shown && $0.kind.asksCard }) { sampleStats(every: 4) }
        if tick % 5 == 0 { refreshState() }
        if let w = waiting, let a = Driver.liveAnswer(), a.number > w.number { waiting = nil; refreshState(); tell(a, what: w.what) }
    }

    /// Every second reading is asked for one second before it is looked at; the driver itself reads at most once a second and not while the video engine is on.
    private func sampleStats(every seconds: Int) {
        if let s = Driver.cardStats(), s.reading != stats?.reading || stats == nil {
            refused = !s.ok
            if s.ok {
                stats = s; statsAt = Date()
                if let u = s.usage { usage = Array((usage + [u]).suffix(BarPart.kept)) }
                if let w = s.watts, !statsWanted.isEmpty {      // the OC page's charts: what was read for the menu bar alone is not in them
                    power.append(PowerSample(time: Date(), watts: w, hotspot: s.hotspot ?? hotspot ?? 0, mhz: s.coreMHz ?? 0))
                    let cut = Date().addingTimeInterval(-Double(historySeconds))
                    if let i = power.firstIndex(where: { $0.time >= cut }), i > 0 { power.removeFirst(i) }
                }
            } else if stats == nil || Date().timeIntervalSince(statsAt) > 15 { stats = s }      // a short "busy" keeps the last values on the page
        }
        // by the clock, not by the ticks, which may come late; after a "busy" (nothing was sent to the card then) again after two seconds
        if live, Date().timeIntervalSince(askedAt) > Double(refused ? 2 : seconds) - 0.5 { askedAt = Date(); _ = Driver.applyLive("stats") }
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
        let boost = Driver.bringupProperty("Navi48,BusyBoost") ?? ""
        boostInForce = boost.hasPrefix("on, smart") ? .smart : boost.hasPrefix("on") ? .always : .off
        tune = TuneState(Driver.bringupProperty("Navi48,Tune"))
        live = Driver.liveAnswer() != nil
        let ix = Driver.bringupProperty("Navi48,IdleX") ?? ""
        idleFix = ix.hasPrefix("armed 0") || ix.isEmpty ? T("off (the card stays at full clock on the desktop too)") : T("on (the card rests when idle)")
        gfxMinInForce = Driver.bringupProperty("Navi48,GfxClockMinimum") ?? "?"

        curveSaved = Driver.nvram("navi48-fan-curve").flatMap { FanCurve($0) }
        zeroSaved = Driver.nvram("navi48-fan-zero").map { $0 != "0" }
        boostSaved = Driver.nvram("navi48-boost").flatMap { Int($0) }.flatMap { BoostMode(rawValue: $0) } ?? .off
        tuneSaved = Driver.nvram("navi48-tune").flatMap { Tune($0) } ?? Tune()
        gfxMinSaved = (try? String(contentsOfFile: "/usr/local/navi48/nb/always-gfxmin", encoding: .utf8)).flatMap { Int($0.trimmingCharacters(in: .whitespacesAndNewlines)) }
    }

    /// The saved busy boost is not in force, and no app or profile with a mode of its own is the reason. While the driver waits for the end of a video the
    /// profile before is still in the card, with its busy boost.
    var boostWaits: Bool {
        guard boostSaved != boostInForce else { return false }
        guard let a = Driver.bringupProperty("Navi48,Profile").flatMap({ ProfileAnswer($0) }) else { return true }
        return a.slot == 0 && !a.waits
    }

    /// Settings saved but not in force yet (they need a restart).
    var pendingChanges: [String] {
        var out: [String] = []
        if curveSaved != curveInForce { out.append(T("Fan curve")) }
        if let z = zeroSaved, z != zeroInForce { out.append(T("Zero RPM")) }
        if boostWaits { out.append(T("Busy boost")) }
        // a setting the driver looked at and did not take (held, refused) does not come with one more restart
        if tune.known, tuneSaved != tune.inForce, !powerOnItsWay, tune.status.isEmpty || tuneCleared { out.append(T("OC settings")) }
        if let g = gfxMinSaved {
            if !gfxMinInForce.hasPrefix("\(g) MHz") { out.append(T("GPU clock floor")) }
        } else if gfxMinInForce.contains("MHz") { out.append(T("GPU clock floor")) }
        return out
    }

    /// 0.1.203: the OC page's power limit goes out some seconds after the displays are up, waits while a video plays, and gives way to a profile's own limit:
    /// no restart brings it then.
    private var powerOnItsWay: Bool {
        guard let a = Driver.bringupProperty("Navi48,Profile").flatMap({ ProfileAnswer($0) }), a.slot != 0 || a.starting else { return false }
        var saved = tuneSaved, now = tune.inForce
        saved.pptCut = 0; now.pptCut = 0
        return saved == now
    }
    /// Worth one more question: a deep undervolt in one step, or anything above stock.
    func isBold(_ n: Tune) -> Bool {
        let now = tune.inForce
        return (n.uvMv > 50 && n.uvMv > now.uvMv + 20) || n.pptCut < min(now.pptCut, 0) || n.clkCut < min(now.clkCut, 0) || n.memUp > now.memUp
    }

    // ---- whose voltage, clock offset and VRAM clock the driver finds at the next start (nil = Default's) ----
    /// NVRAM holds one set. While it is a profile's, Default's own is kept here; the power limit in NVRAM is always Default's.
    func commitStart(_ id: UUID?, own: CardSet) {
        startID = id; editStart = id
        storedDefault = id == nil ? nil : own
        UserDefaults.standard.set(id?.uuidString, forKey: "startProfile")
        UserDefaults.standard.set(storedDefault.flatMap { try? JSONEncoder().encode($0) }, forKey: "defaultCard")
    }
    /// Default's saved settings.
    var tuneDefault: Tune { startID == nil ? tuneSaved : tuneSaved.with(storedDefault ?? tuneSaved.card) }
    /// What the Default page starts from; values that ended in a freeze are not offered again with one click.
    var tuneStart: Tune { startID == nil && tune.held && !tuneCleared ? Tune() : tuneDefault }
    /// The driver looked at the saved values and did not take them, and nobody has saved them again since.
    var tuneRefused: Bool { tune.known && !tune.status.isEmpty && !tuneCleared }
    /// Default's Overclocking page has a change that is not saved.
    var editsOC: Bool { (tune.known && editTune != tuneStart) || editGfxMin != gfxMinSaved || editStart != startID }
    func revertOC() { editTune = tuneStart; editGfxMin = gfxMinSaved; editStart = startID }

    var ownCurve: Bool { fanOwn ?? (curveSaved != nil) }
    var fanChanged: Bool { ownCurve ? editCurve != curveSaved : curveSaved != nil }
    func revertFan() { fanOwn = nil; if let c = curveSaved ?? curveInForce { editCurve = c } }
    func saveFanPage() {
        if ownCurve { saveCurve() } else { saveDefaultFan() }
        if ownCurve ? editCurve == curveSaved : curveSaved == nil { fanOwn = nil }      // else it was cancelled: the page keeps what was chosen
    }
    /// With one password: the card's settings and, from Default's page, the lowest GPU clock, each only if it is another one than saved. False = cancelled or failed.
    /// `again`: saved values that are switched off or refused are saved once more, which lets the driver try them.
    func saveOC(_ t: Tune, again: Bool, floor: Bool) -> Bool {
        var commands: [String] = [], what: [String] = []
        if tune.known, t != tuneSaved || again {
            guard tune.allows(t) else { return false }
            commands.append(Self.tuneCommand(t)); what.append(Self.tuneWords(t))
        }
        if floor, editGfxMin != gfxMinSaved { commands += Self.gfxMinCommands(editGfxMin); what.append(editGfxMin.map { T("GPU clock floor ({0} MHz)", $0) } ?? T("GPU clock floor (off)")) }
        guard !commands.isEmpty else { message = T("Saved."); return true }
        return save(commands, what: what.joined(separator: ", "))
    }

    // ---- saving ----
    /// `now`: the name the driver knows this setting by when it can take it at once (kernel 0.1.199 or newer); it is saved for every start as well.
    @discardableResult private func save(_ commands: [String], what: String, now: String? = nil) -> Bool {
        busy = true; message = nil; waiting = nil
        let name = live && now == "boost" ? now : nil      // OC and fan settings are for the next start: sent while the displays run they stop the card
        let err = Driver.runAsAdmin(commands, prompt: name != nil ? T("RDNA4 Control will apply and save: {0}.", what) : T("RDNA4 Control will save: {0} (takes effect after a restart).", what))
        busy = false
        refreshState()
        if let err { message = err.contains("-128") || err.lowercased().contains("cancel") ? T("Cancelled, nothing changed.") : T("Could not save: {0}", err) }
        else if let name { applyNow(name, what: what) }
        else { message = T("{0} saved. It takes effect after a restart.", what) }
        return err == nil
    }

    private func applyNow(_ name: String, what: String) {
        let before = Driver.liveAnswer()?.number ?? 0
        guard Driver.applyLive(name) else { message = T("{0} saved. It takes effect after a restart.", what); return }
        busy = true; message = T("{0}: applying…", what)
        Task { @MainActor in
            for _ in 0..<50 {
                try? await Task.sleep(nanoseconds: 150_000_000)
                if let a = Driver.liveAnswer(), a.number > before { busy = false; refreshState(); tell(a, what: what); return }
            }
            busy = false; refreshState()
            message = T("{0} saved. The driver did not answer yet; it takes effect after a restart at the latest.", what)
        }
    }

    private func tell(_ a: LiveAnswer, what: String) {
        switch a.word {
        case "applied":
            message = a.detail.contains("after the profile") ? T("{0}: saved. The running app keeps its own busy boost until it ends.", what)
                : a.detail.contains("memory clock") ? T("{0}: in force now, the VRAM clock after a restart.", what) : T("{0}: in force now, and saved for every start.", what)
        case "waiting": waiting = (a.number, what); message = T("{0} saved. The card is busy (a video is playing or a display changes): it is applied by itself as soon as the card is free.", what)
        case "next start": message = T("{0} saved. With a raised VRAM clock it takes effect after a restart.", what)
        case "not now": message = T("{0} saved. The card stayed busy: it takes effect after a restart.", what)
        default: message = T("{0} was not applied: {1}.", what, a.detail)
        }
    }

    func saveCurve() {
        guard editCurve.problem(limits) == nil else { return }
        save(["/usr/sbin/nvram navi48-fan-curve=\(editCurve.nvramValue)"], what: T("Fan curve"), now: "fan")
    }
    /// Safari's GPU path on / off (rc7l): at once, no restart; the installed guard helper makes or takes back the links.
    func setSafariGPU(_ on: Bool) {
        busy = true; message = nil
        let sw = Driver.safariSwitch, helper = Driver.safariHelper
        let cmds = (on ? ["/bin/rm -f \(sw)"] : ["/usr/bin/touch \(sw)", "/bin/chmod 644 \(sw)"]) + ["N48G_DIR=/usr/local/navi48/nb /bin/sh \(helper)"]
        let err = Driver.runAsAdmin(cmds, prompt: on ? T("RDNA4 Control will turn Safari's GPU path on.") : T("RDNA4 Control will turn Safari's GPU path off."))
        busy = false
        refreshVideo()
        if let err { message = err.contains("-128") || err.lowercased().contains("cancel") ? T("Cancelled, nothing changed.") : T("Could not change it: {0}", err) }
        else { message = on ? (video.safariMetal ? T("Safari uses the card again. Quit Safari and open it again.") : T("Turned on, but the link could not be made: see RDNA4 Report (safari.txt)."))
                            : T("Safari draws and decodes video in software now. Quit Safari and open it again.") }
    }
    /// The card as it came: no curve of ours, Zero RPM on. (nvram -d fails when there is no curve: that is fine.)
    func saveDefaultFan() {
        save(["( /usr/sbin/nvram -d navi48-fan-curve 2>/dev/null || /usr/bin/true )", "/usr/sbin/nvram navi48-fan-zero=1"], what: T("Default fan profile"), now: "fan")
    }
    /// The menu bar's fan row: a ready-made curve or, with nil, the card's own speed. Zero RPM stays as it is.
    func saveFan(_ c: FanCurve?) {
        guard let c else {
            save(["( /usr/sbin/nvram -d navi48-fan-curve 2>/dev/null || /usr/bin/true )"], what: T("The card's own fan speed"), now: "fan")
            return
        }
        guard c.problem(limits) == nil else { message = T("This curve does not fit the card's limits."); return }
        editCurve = c
        save(["/usr/sbin/nvram navi48-fan-curve=\(c.nvramValue)"], what: T("Fan curve"), now: "fan")
    }
    func saveZero(fansMayStop: Bool) { save(["/usr/sbin/nvram navi48-fan-zero=\(fansMayStop ? 1 : 0)"], what: fansMayStop ? T("Zero RPM on") : T("Zero RPM off"), now: "fan") }
    func saveBoost(_ mode: BoostMode) { save(["/usr/sbin/nvram navi48-boost=\(mode.rawValue)"], what: T("Busy boost ({0})", mode.name.lowercased()), now: "boost") }
    /// The marker goes back to 0 together with the setting: "the user looked at it and wants it (again)".
    private static func tuneCommand(_ t: Tune) -> String { "/usr/sbin/nvram navi48-tune=\(t.nvramValue) navi48-tune-run=0 navi48-profiles-run=0" }
    private static func tuneWords(_ t: Tune) -> String { t.isStock ? T("Stock voltage, power limit and clocks") : T("OC settings ({0})", t.text) }
    private var tuneCleared: Bool { Driver.nvram("navi48-tune-run") == "0" }
    private static func gfxMinCommands(_ mhz: Int?) -> [String] {
        guard let mhz, gfxFloor.contains(mhz) else { return ["/bin/rm -f /usr/local/navi48/nb/always-gfxmin", "/usr/sbin/nvram navi48-gfxmin=0"] }
        return ["/bin/echo \(mhz) > /usr/local/navi48/nb/always-gfxmin", "/usr/sbin/nvram navi48-gfxmin=\(mhz)"]
    }
}
