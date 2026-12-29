// Views.swift - the window: on the left the profile, the pages, Apply and Revert; on the right the page (Monitor, Overclocking, Fan, Video, Menu bar).
// The left column with its Apply and Revert is LACT's arrangement (github.com/ilya-zlobintsev/LACT, MIT); no code of it is used (see Look.swift).
import SwiftUI
import Charts

@main
struct RDNA4ControlApp: App {
    @NSApplicationDelegateAdaptor(AppDelegate.self) private var delegate
    @StateObject private var model = Model()
    @StateObject private var profiles = ProfileModel()
    var body: some Scene {
        WindowGroup("RDNA4 Control", id: "control") {      // 1.16.0: another id than before, so the window opens at its new size once
            MainView().environmentObject(model).environmentObject(profiles).frame(minWidth: 940, minHeight: 620)
        }
        .windowStyle(.hiddenTitleBar)
        .windowResizability(.contentMinSize)
        .defaultSize(width: 1160, height: 900)
        MenuBarExtra {
            MenuPanel().environmentObject(model).environmentObject(profiles)
        } label: {
            Image(nsImage: BarPicture.make(model, profiles))
        }
        .menuBarExtraStyle(.window)
    }
}

enum Page: String, CaseIterable, Identifiable {
    case monitor, oc, fan, video, menubar
    var id: String { rawValue }
    var title: String {
        switch self {
        case .monitor: return T("Monitor")
        case .oc: return T("Overclocking")
        case .fan: return T("Fan")
        case .video: return T("Video")
        case .menubar: return T("Menu bar")
        }
    }
    var symbol: String {
        switch self {
        case .monitor: return "thermometer.medium"
        case .oc: return "slider.horizontal.3"
        case .fan: return "fanblades"
        case .video: return "play.rectangle"
        case .menubar: return "menubar.rectangle"
        }
    }
    static func of(_ s: String) -> Page { Page(rawValue: s) ?? .monitor }
}

struct MainView: View {
    @EnvironmentObject var m: Model
    @EnvironmentObject var p: ProfileModel
    var body: some View {
        HStack(spacing: 0) {
            Sidebar()
            Rectangle().fill(Color.black.opacity(0.4)).frame(width: 1).ignoresSafeArea()
            VStack(spacing: 0) {
                PageHead(page: Page.of(m.page))
                content
            }
            .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .top)
            .background(Look.window.ignoresSafeArea())
        }
        .id(m.language)      // every text again in the new language
        .onAppear {
            let model = m
            p.unsaved = { [weak model] in model?.editsOC ?? false }
            p.follow(again: true)
        }
        .buttonStyle(SoftButton()).groupBoxStyle(CardBox()).tint(Look.blue)
        .preferredColorScheme(.dark)
    }
    @ViewBuilder private var content: some View {
        switch Page.of(m.page) {
        case .monitor: Scrolled { MonitorView() }
        case .oc: Scrolled { OCView() }
        case .fan: Scrolled { FanView() }
        case .video: Scrolled { VideoView() }
        case .menubar: MenuBarPage().padding(.bottom, 20).pageWidth()
        }
    }
}

struct PageHead: View {
    @EnvironmentObject var m: Model
    let page: Page
    var body: some View {
        HStack(spacing: 8) {
            Text(page.title).font(.system(size: 21, weight: .bold)).allowsHitTesting(false)
            Spacer()
            if page == .oc { Button(m.charts ? T("Hide charts") : T("Show charts")) { m.charts.toggle() } }
            LanguagePicker()
        }.frame(height: 36).padding(.top, 4).padding(.bottom, 14).pageWidth()
        .background(TitleArea().ignoresSafeArea(edges: .top))
    }
}

// ---------------- the left column ----------------
struct Sidebar: View {
    @EnvironmentObject var m: Model
    @EnvironmentObject var p: ProfileModel
    @State private var confirmRestart = false
    var body: some View {
        VStack(alignment: .leading, spacing: 0) {
            Text("RDNA4 Control").font(.system(size: 14, weight: .bold)).frame(maxWidth: .infinity).padding(.bottom, 14).allowsHitTesting(false)
                .background(TitleArea().ignoresSafeArea(edges: .top))
            caption(T("GPU"))
            Text(Driver.cardName).font(.system(size: 13, weight: .semibold)).lineLimit(1).minimumScaleFactor(0.8)
                .padding(.horizontal, 12).frame(maxWidth: .infinity, alignment: .leading).frame(height: 34)
                .background(RoundedRectangle(cornerRadius: 8).fill(Look.control.opacity(0.6)))
            if p.supported {
                caption(T("Profile")).padding(.top, 10)
                ProfileChooser()
            }
            RowLine().padding(.vertical, 10).padding(.horizontal, 4)
            ForEach(Page.allCases) { x in PageButton(page: x, on: Page.of(m.page) == x) { m.page = x.rawValue } }
            Spacer(minLength: 12)
            messages
            RowLine().padding(.bottom, 10).padding(.horizontal, 4)
            ApplyButtons()
        }
        .padding(.horizontal, 10).padding(.bottom, 12).padding(.top, 4)
        .frame(width: 232)
        .background(Look.side.ignoresSafeArea())
    }
    private func caption(_ s: String) -> some View { Text(s).font(.system(size: 12)).foregroundStyle(.secondary).padding(.leading, 4).padding(.bottom, 4) }
    private var messages: some View {
        VStack(alignment: .leading, spacing: 8) {
            if let t = m.message { Text(t).small().fixedSize(horizontal: false, vertical: true) }
            if let t = p.message { Text(t).small().fixedSize(horizontal: false, vertical: true) }
            if !m.pendingChanges.isEmpty {
                Text(T("Waiting for a restart: {0}", m.pendingChanges.joined(separator: ", "))).font(.system(size: 12)).foregroundStyle(.orange).fixedSize(horizontal: false, vertical: true)
                Button(T("Restart…")) { confirmRestart = true }.buttonStyle(SoftButton(wide: true))
            }
        }
        .padding(.horizontal, 4).padding(.bottom, 10)
        .confirmationDialog(T("Restart the Mac now?"), isPresented: $confirmRestart) {
            Button(T("Restart"), role: .destructive) { Driver.restart() }
            Button(T("Cancel"), role: .cancel) {}
        } message: { Text(T("Save your open documents. Saved settings take effect at startup.")) }
    }
}

struct PageButton: View {
    let page: Page
    let on: Bool
    let open: () -> Void
    @State private var over = false
    init(page: Page, on: Bool, open: @escaping () -> Void) { self.page = page; self.on = on; self.open = open }
    var body: some View {
        Button(action: open) {
            HStack(spacing: 10) {
                Image(systemName: page.symbol).font(.system(size: 13)).frame(width: 18).foregroundStyle(on ? Color.white : Color.secondary)
                Text(page.title).font(.system(size: 14)).lineLimit(1)
                Spacer(minLength: 0)
            }
            .padding(.horizontal, 12).frame(height: 36)
            .background(RoundedRectangle(cornerRadius: 8).fill(on ? Look.control : Color.white.opacity(over ? 0.05 : 0)))
            .contentShape(Rectangle())
        }.buttonStyle(.plain).onHover { over = $0 }.padding(.bottom, 2)
    }
}

/// Saves what was changed (macOS asks for the password where the driver has to know it), or takes it back.
struct ApplyButtons: View {
    @EnvironmentObject var m: Model
    @EnvironmentObject var p: ProfileModel
    @State private var confirm = false
    private enum Work { case nothing, card, fan, profiles }

    private var onCard: Bool { Page.of(m.page) == .oc && p.shownProfile == nil }      // Default's Overclocking page
    /// The profile whose start settings are asked for; one that was deleted does not count.
    private var begin: UUID? { m.editStart.flatMap { id in p.edited.contains { $0.id == id } ? id : nil } }
    /// What the driver should find at the next start: Default's power limit with the start settings of that profile.
    private var target: Tune {
        let base = onCard ? m.editTune : m.tuneDefault
        guard let id = begin, let x = p.edited.first(where: { $0.id == id }) else { return base }
        return base.with(x.card ?? m.tuneDefault.card)      // one without values of its own keeps what Default had until now
    }
    private var cardWaits: Bool { m.tune.known && (target != m.tuneSaved || begin != m.startID) }
    /// Values the driver did not take can be saved once more, on the page they stand on.
    private var again: Bool { m.tuneRefused && (onCard || (Page.of(m.page) == .oc && p.shownProfile?.id == begin)) }

    private var work: Work {
        switch Page.of(m.page) {
        case .oc:
            if onCard {
                if m.editGfxMin != m.gfxMinSaved || cardWaits || again || (m.tune.known && m.editTune != m.tuneDefault) { return .card }
            } else if cardWaits || again { return .profiles }
        case .fan: if m.fanChanged { return .fan }
        default: break
        }
        return p.dirty ? .profiles : .nothing
    }
    private var ready: Bool {
        guard !m.busy else { return false }
        switch work {
        case .nothing: return false
        case .fan: return !m.ownCurve || m.editCurve.problem(m.limits) == nil
        case .card, .profiles: return !m.tune.known || target == m.tuneSaved || m.tune.allows(target)
        }
    }
    private var canRevert: Bool {
        let profiles = p.edited != p.saved || m.editStart != m.startID
        switch work {
        case .nothing: return false
        case .card: return profiles || m.editTune != m.tuneStart || m.editGfxMin != m.gfxMinSaved
        case .fan: return true
        case .profiles: return profiles
        }
    }
    private var above: Bool { p.dirty && work != .fan && p.edited.contains { ($0.percent ?? 0) > 100 } }
    private var bold: Bool {
        guard m.tune.known, work == .card || work == .profiles else { return false }
        return target != m.tuneSaved ? m.isBold(target) : again && !target.isStock
    }

    var body: some View {
        VStack(spacing: 6) {
            Button(T("Apply")) { if above || bold { confirm = true } else { apply() } }.buttonStyle(SoftButton(kind: .main, wide: true)).disabled(!ready)      // no Return shortcut: Return ends the typing in a number box
            Button(T("Revert")) { revert() }.buttonStyle(SoftButton(wide: true)).disabled(!canRevert)
        }
        .confirmationDialog(above ? T("Save a power limit above 100 %?") : T("Save {0}?", target.text), isPresented: $confirm) {
            Button(T("Save it"), role: .destructive) { apply() }
            Button(T("Cancel"), role: .cancel) {}
        } message: { Text(warning) }
    }
    private var warning: String {
        var out: [String] = []
        if above { out.append(T("The card gets hotter and louder in that profile. It stays inside the card's own limits.")) }
        if bold { out.append(T("This is a big step. The picture can break or the Mac can freeze; save your open documents first. After a freeze the next start uses the stock values.")) }
        return out.joined(separator: "\n")
    }
    private func apply() {
        let now = work
        if now == .nothing { return }
        if now == .fan { m.saveFanPage(); return }
        let wanted = target, id = begin, retry = again, own = onCard ? m.editTune.card : m.tuneDefault.card      // read before anything is saved
        // a change of Default's is for Default alone: the profiles that showed its values keep the ones they showed
        if now == .card, own != m.tuneDefault.card { p.keepCards(m.tuneDefault.card) }
        if now == .card, AppProfile.floors, m.editGfxMin != m.gfxMinSaved { p.keepFloors(m.gfxMinSaved ?? 0) }
        if p.dirty, !p.save() { return }
        guard now == .card || (m.tune.known && (wanted != m.tuneSaved || id != m.startID || retry)) else { return }
        if m.saveOC(wanted, again: retry, floor: now == .card) { m.commitStart(id, own: own) }      // else it was cancelled: the page keeps what was chosen
    }
    private func revert() {
        switch work {
        case .nothing: break
        case .fan: m.revertFan()
        case .card: p.revert(); m.revertOC()
        case .profiles: p.revert(); m.editStart = m.startID
        }
    }
}

// ---------------- Monitor ----------------
struct MonitorView: View {
    @EnvironmentObject var m: Model
    @EnvironmentObject var p: ProfileModel
    var body: some View {
        TwoColumns {
            Level(T("Hot spot"), Readings.text(m.hotspot, "°C"), Readings.number(m.hotspot), of: 110, tint: tempColor(m.hotspot))
            Level(T("Fan Speed"), Readings.text(m.fan, "rpm"), Readings.number(m.fan), of: 4000)
            Cell(name: T("Profile"), value: p.staying ?? p.running?.name ?? T("Default"))
            Cell(name: T("Busy boost"), value: m.boostInForce.name)
        }
        Part(T("Last {0} minutes", m.historySeconds / 60)) { chart.padding(14).cardBack() }
        Part(T("Driver")) {
            TwoColumns {
                Cell(name: T("Kernel driver"), value: m.kernelVersion)
                Cell(name: T("Metal driver"), value: m.metalVersion)
                Cell(name: T("Idle fix"), value: m.idleFix)
                Cell(name: T("GPU clock floor"), value: m.gfxMinInForce)
                Cell(name: T("Fan (driver report)"), value: m.fanSettings.isEmpty ? "–" : m.fanSettings)
            }
        }
        Text(T("Hot spot = the hottest point of the GPU die (not VRAM). Read once a second from the card's own sensor; it puts no load on the GPU.")).small()
    }
    private var chart: some View {
        Chart {
            ForEach(m.samples) { s in
                LineMark(x: .value("Time", s.time), y: .value("°C", s.hotspotC), series: .value("Series", "Hot spot (°C)"))
                    .foregroundStyle(by: .value("Series", "Hot spot (°C)"))
                LineMark(x: .value("Time", s.time), y: .value("°C", Double(s.fanRPM) / 40.0), series: .value("Series", "Fan (rpm ÷ 40)"))
                    .foregroundStyle(by: .value("Series", "Fan (rpm ÷ 40)"))
            }
        }
        .chartForegroundStyleScale(["Hot spot (°C)": Color.red, "Fan (rpm ÷ 40)": Look.blue])
        .chartYScale(domain: 20...110)
        .frame(height: 260)
    }
}

func tempColor(_ t: Int?) -> Color {
    guard let t else { return .secondary }
    return t >= 90 ? .red : t >= 80 ? .orange : .green
}

// ---------------- Fan ----------------
struct FanView: View {
    @EnvironmentObject var m: Model
    @EnvironmentObject var p: ProfileModel
    @State private var dragIndex: Int? = nil
    private var inForce: String {
        let curve = m.curveInForce?.nvramValue ?? T("the card's own speed")
        let zero = m.zeroInForce == nil ? "" : m.zeroInForce == true ? T(", Zero RPM on") : T(", Zero RPM off")
        return T("In force now: {0}", curve + zero)
    }
    var body: some View {
        let problem = m.editCurve.problem(m.limits)
        TwoColumns {
            Level(T("Hot spot"), Readings.text(m.hotspot, "°C"), Readings.number(m.hotspot), of: 110, tint: tempColor(m.hotspot))
            Level(T("Fan Speed"), Readings.text(m.fan, "rpm"), Readings.number(m.fan), of: 4000)
        }
        Part(T("Fan Control"), note: p.shownProfile != nil ? T("The fan settings are the same in every profile.") : "") {
            VStack(alignment: .leading, spacing: 12) {
                Segments([T("Default (card)"), T("Curve")], on: m.ownCurve ? 1 : 0) { m.fanOwn = $0 == 1 }.disabled(m.busy)
                if m.ownCurve { editor(problem) } else {
                    Text(T("The card's firmware sets the fan speed by itself. With Zero RPM on, the fans stand still while the card is cool and start when it gets warm: 0 rpm on the desktop is normal then."))
                        .font(.system(size: 13)).foregroundStyle(.secondary).fixedSize(horizontal: false, vertical: true)
                }
            }.padding(12).cardBack()
            Rows {
                HStack(spacing: 16) {
                    RowName(name: T("Zero RPM"), note: T("changes after a restart"))
                    Spacer()
                    Toggle("", isOn: Binding(get: { m.zeroSaved ?? m.zeroInForce ?? false }, set: { m.saveZero(fansMayStop: $0) })).labelsHidden().toggleStyle(.switch).disabled(m.busy)
                }.rowSpace().help(T("On: the fans stand still while the card is cool, as the factory setting does. Off: they always turn."))
            }
            Text(inForce).small()
        }
    }
    @ViewBuilder private func editor(_ problem: String?) -> some View {
        HStack(spacing: 8) {
            Text(T("Curves:")).foregroundStyle(.secondary)
            ForEach(FanCurve.presets, id: \.name) { p in
                Button(p.name) { m.editCurve = p.curve; m.message = p.note }.help(p.note)
            }
        }
        Chart {
            ForEach(Array(m.editCurve.points.enumerated()), id: \.offset) { i, p in
                LineMark(x: .value("°C", p.temp), y: .value("%", p.pwm), series: .value("E", "yeni"))
                    .foregroundStyle(Look.blue)
                PointMark(x: .value("°C", p.temp), y: .value("%", p.pwm))
                    .symbolSize(dragIndex == i ? 260 : 160).foregroundStyle(Look.blue)
                    .annotation(position: .top) { Text("\(p.temp)° · %\(p.pwm)").font(.caption2) }
            }
            if let c = m.curveInForce, c != m.editCurve {
                ForEach(Array(c.points.enumerated()), id: \.offset) { _, p in
                    LineMark(x: .value("°C", p.temp), y: .value("%", p.pwm), series: .value("E", "in force"))
                        .foregroundStyle(.gray.opacity(0.5)).lineStyle(StrokeStyle(lineWidth: 1, dash: [4, 3]))
                }
            }
            if let t = m.hotspot {
                RuleMark(x: .value("°C", t)).foregroundStyle(tempColor(t).opacity(0.6))
                    .annotation(position: .bottom, alignment: .leading) { Text(T("now {0} °C", t)).font(.caption2).foregroundStyle(tempColor(t)) }
            }
        }
        .chartXScale(domain: m.limits.tempMin...m.limits.tempMax)
        .chartYScale(domain: 0...100)
        .chartXAxisLabel(T("Hot spot") + " (°C)")
        .chartYAxisLabel(T("Fan") + " (%)")
        .chartOverlay { proxy in
            GeometryReader { geo in
                Rectangle().fill(.clear).contentShape(Rectangle())
                    .gesture(DragGesture(minimumDistance: 0)
                        .onChanged { v in
                            guard let plot = proxy.plotFrame else { return }
                            let origin = geo[plot].origin
                            let loc = CGPoint(x: v.location.x - origin.x, y: v.location.y - origin.y)
                            if dragIndex == nil {
                                var best: (Int, CGFloat)? = nil
                                for (i, p) in m.editCurve.points.enumerated() {
                                    guard let px = proxy.position(forX: p.temp), let py = proxy.position(forY: p.pwm) else { continue }
                                    let d = hypot(px - loc.x, py - loc.y)
                                    if d < 30 && (best == nil || d < best!.1) { best = (i, d) }
                                }
                                dragIndex = best?.0
                            }
                            guard let i = dragIndex, let t: Double = proxy.value(atX: loc.x), let f: Double = proxy.value(atY: loc.y) else { return }
                            m.editCurve.points[i].temp = min(max(Int(t.rounded()), m.limits.tempMin), m.limits.tempMax)
                            m.editCurve.points[i].pwm = min(max(Int(f.rounded()), m.limits.pwmMin), m.limits.pwmMax)
                        }
                        .onEnded { _ in dragIndex = nil })
            }
        }
        .frame(height: 320)
        Text(T("Drag the points or set them one by one below. Blue = new curve, grey dashed = the one in force now.")).font(.caption).foregroundStyle(.secondary)
        HStack(alignment: .top, spacing: 10) {
            ForEach(0..<FanCurve.pointCount, id: \.self) { i in
                VStack(alignment: .leading, spacing: 4) {
                    Text(T("Point {0}", i + 1)).font(.caption).foregroundStyle(.secondary)
                    Stepper("\(m.editCurve.points[i].temp) °C", value: $m.editCurve.points[i].temp, in: m.limits.tempMin...m.limits.tempMax)
                    Stepper("%\(m.editCurve.points[i].pwm)", value: $m.editCurve.points[i].pwm, in: m.limits.pwmMin...m.limits.pwmMax)
                }
                .padding(8).background(RoundedRectangle(cornerRadius: 8).fill(Look.control.opacity(0.6)))
            }
        }
        if let problem { Label(problem, systemImage: "exclamationmark.triangle").foregroundStyle(.red) }
        else { Label(T("The curve meets the driver's rules."), systemImage: "checkmark.circle").foregroundStyle(.green) }
    }
}

// ---------------- Video (read only) ----------------
/// The Video tab: the Turkish text stands beside the English one, the other languages come from Strings.swift.
func L(_ tr: String, _ en: String) -> String { AppLanguage.now == .tr ? tr : T(en) }
struct VideoView: View {
    @EnvironmentObject var m: Model
    var body: some View {
        let v = m.video
        VStack(alignment: .leading, spacing: 16) {
            GroupBox(L("AV1 / VP9 donanım çözme", "AV1 / VP9 hardware decoding")) {
                Grid(alignment: .leading, horizontalSpacing: 16, verticalSpacing: 6) {
                    GridRow {
                        Text(L("Donanımla AV1 (VideoToolbox)", "Hardware AV1 (VideoToolbox)")).foregroundStyle(.secondary)
                        StatusText(ok: v.hardwareAV1, text: v.hardwareAV1 ? L("var", "yes") : L("yok (AV1 videolar işlemcide çözülür)", "no (AV1 videos are decoded on the CPU)"))
                    }
                    GridRow {
                        Text(L("AV1 eklentisi", "AV1 plug-in")).foregroundStyle(.secondary)
                        StatusText(ok: v.av1Plugin != nil, text: v.av1Plugin.map { L("kurulu, sürüm \($0)", "installed, version \($0)") } ?? L("kurulu değil (\(Driver.av1PluginPath))", "not installed (\(Driver.av1PluginPath))"))
                    }
                    GridRow {
                        Text(T("Metal for Safari")).foregroundStyle(.secondary)
                        StatusText(ok: v.safariMetal, text: (v.safariMetal ? L("açık: ", "on: ") : L("kapalı: ", "off: ")) + v.safariReason)
                    }
                    GridRow {
                        Text(L("Video sürücüsü Safari için", "Video driver for Safari")).foregroundStyle(.secondary)
                        StatusText(ok: v.safariVideo, text: (v.safariVideo ? L("açık: ", "on: ") : L("kapalı: ", "off: ")) + v.safariVideoReason)
                    }
                    GridRow {
                        Text("authenticated-root").foregroundStyle(.secondary)
                        Text(v.authRootDisabled.map { $0 ? L("kapalı (AV1 eklentisi kurulabilir)", "disabled (the AV1 plug-in can be installed)") : L("açık (sistem birimine yazılamaz: AV1 eklentisi kurulamaz; Safari yine kartı kullanır)", "enabled (the system volume cannot be written: no AV1 plug-in; Safari still uses the card)") } ?? "?")
                    }
                }.frame(maxWidth: .infinity, alignment: .leading).padding(4)
            }
            if v.safariHelperThere {
                HStack {
                    if v.safariSwitchedOff || !v.safariMetal {
                        Button(L("Safari'de ekran kartını aç", "Turn Safari's GPU path on")) { m.setSafariGPU(true) }.disabled(m.busy)
                    } else {
                        Button(L("Safari'de ekran kartını kapat", "Turn Safari's GPU path off")) { m.setSafariGPU(false) }.disabled(m.busy)
                    }
                    if v.safariSwitchedOff { Text(L("kapalı (kullanıcı kapattı)", "switched off by you")).font(.caption).foregroundStyle(.secondary) }
                    Spacer()
                }
            }
            Text(L("Safari yolu (rc7l): sürücü, Safari'nin GPU işleminin kod yükleyebildiği bir yerde ikinci bir adla durur (aynı dosyalar, kopya yok, Data biriminde): Safari authenticated-root açıkken de çizer ve H.264 / HEVC'yi kartta çözer. AV1 eklentisi ise sistem biriminde durur; kurulum programı onu yalnızca authenticated-root kapalıyken (isteğe bağlı) kurar. Yoksa AV1 işlemcide çözülür.", "Safari's path (rc7l): the driver also has a second name where Safari's GPU process may load code from (the same files, no copy, on the Data volume): Safari draws and decodes H.264 / HEVC on the card even with authenticated-root enabled. The AV1 plug-in lives on the system volume; the installer adds it (optional) only while authenticated-root is disabled. Otherwise AV1 is decoded on the CPU."))
                .font(.caption).foregroundStyle(.secondary).fixedSize(horizontal: false, vertical: true)
            GroupBox {
                VStack(alignment: .leading, spacing: 8) {
                    Text(L("YouTube'da AV1", "AV1 on YouTube")).font(.headline)
                    Text(L("Safari: hiçbir şey gerekmez. YouTube AV1'i (ya da VP9'u) kendisi gönderir; AV1, VP9 ve H.264 / HEVC kartta çözülür.\nEdge / Chrome: eklenti şart değil. Biçimi YouTube seçer (AV1 ya da VP9), kart ikisini de çözer. İsteğe bağlı kullanıcı betiği yalnızca YouTube'un büyük boyutlarda da AV1 göndermesi içindir: Tampermonkey eklentisini kur, eklenti sayfasında (Edge: edge://extensions, Chrome: chrome://extensions) -> Tampermonkey -> Ayrıntılar -> \"Allow user scripts\" (Kullanıcı betiklerine izin ver) aç, sonra aşağıdaki düğmeye bas ve Tampermonkey'nin açtığı sayfada Yükle'ye bas.\nYouTube canlı yayınlarında AV1 yoktur, VP9 kalır (o da kartta).\nKontrol: videoya sağ tık -> Stats for nerds -> Codecs satırında av01 (ya da vp09).", "Safari: nothing to do. YouTube sends AV1 (or VP9) by itself; AV1, VP9 and H.264 / HEVC are decoded on the card.\nEdge / Chrome: no extension is needed. YouTube picks the format (AV1 or VP9) and the card decodes both. The optional user script only makes YouTube send AV1 at the larger sizes too: install the Tampermonkey extension, open the extension page (Edge: edge://extensions, Chrome: chrome://extensions) -> Tampermonkey -> Details -> turn on \"Allow user scripts\", then press the button below and click Install on Tampermonkey's page.\nYouTube live streams have no AV1; they stay VP9 (on the card too).\nCheck: right-click the video -> Stats for nerds -> the Codecs line shows av01 (or vp09)."))
                        .font(.callout).foregroundStyle(.secondary).fixedSize(horizontal: false, vertical: true)
                    HStack {
                        Button(L("İsteğe bağlı: Edge/Chrome için YouTube AV1 yardımcısını kur", "Optional: install the YouTube AV1 helper for Edge / Chrome")) { m.openYouTubeAV1Helper() }
                        Spacer()
                    }
                    Text(L("Betiği varsayılan tarayıcıda açar (GitHub, tools/youtube-av1). Betik, AV1 ayrıştırıcısı ve eklenti yapısı github.com/wh0ami7/vcn-video-decoders'tan (MIT, DrogaBox & Izzy).", "Opens the script in the default browser (GitHub, tools/youtube-av1). The script, the AV1 parser and the plug-in structure come from github.com/wh0ami7/vcn-video-decoders (MIT, DrogaBox & Izzy)."))
                        .font(.caption).foregroundStyle(.secondary).fixedSize(horizontal: false, vertical: true)
                }.padding(6)
            }
            GroupBox(T("Monitor Sound")) {
                let a = m.audio
                let selectedDviOnly = a.targets.first(where: { String($0.encoder) == m.editAudioTarget })?.dviOnly == true
                VStack(alignment: .leading, spacing: 10) {
                    if !a.installed {
                        StatusText(ok: false, text: T("Optional Navi48Audio.kext is not installed."))
                        Text(T("To add monitor sound output, open Monitor Sound (optional) on the release DMG and run monitor-sound.sh on, then restart."))
                            .font(.caption).foregroundStyle(.secondary).fixedSize(horizontal: false, vertical: true)
                    } else {
                        Grid(alignment: .leading, horizontalSpacing: 16, verticalSpacing: 6) {
                            GridRow {
                                Text(T("Status")).foregroundStyle(.secondary)
                                StatusText(ok: a.activeEncoder >= 0, text: a.state.isEmpty ? T("Unknown") : a.state)
                            }
                            GridRow {
                                Text(T("Output display")).foregroundStyle(.secondary)
                                Picker("", selection: $m.editAudioTarget) {
                                    Text(T("Auto (recommended)")).tag("auto")
                                    ForEach(a.targets) { t in
                                        Text(audioTargetPickerLabel(t))
                                            .tag(String(t.encoder))
                                            .disabled(t.dviOnly)
                                    }
                                }
                                .labelsHidden()
                                .pickerStyle(.menu)
                                .frame(maxWidth: 440, alignment: .leading)
                                .disabled(m.busy)
                            }
                        }
                        if !a.targets.isEmpty {
                            VStack(alignment: .leading, spacing: 4) {
                                ForEach(a.targets) { t in
                                    HStack(spacing: 8) {
                                        Text(audioTargetTitle(t))
                                            .font(.caption)
                                            .foregroundStyle(t.dviOnly ? .secondary : .primary)
                                        if t.active {
                                            Text(T("Active"))
                                                .font(.caption2.weight(.semibold))
                                                .padding(.horizontal, 6).padding(.vertical, 2)
                                                .background(Capsule().fill(Color.green.opacity(0.22)))
                                                .foregroundStyle(.green)
                                        }
                                        if t.dviOnly {
                                            Text(T("DVI mode — enable navi48-hdmi3audio=1 via monitor-sound.sh on"))
                                                .font(.caption2)
                                                .foregroundStyle(.orange)
                                        } else if !t.edidAudio {
                                            Text(T("EDID does not report audio"))
                                                .font(.caption2)
                                                .foregroundStyle(.secondary)
                                        }
                                    }
                                }
                            }
                        } else {
                            Text(T("No audio-capable displays reported yet."))
                                .font(.caption).foregroundStyle(.secondary)
                        }
                        HStack(spacing: 8) {
                            Button(T("Apply")) { m.saveAudioTarget(m.editAudioTarget) }
                                .buttonStyle(SoftButton(kind: .main))
                                .disabled(m.busy || m.editAudioTarget == a.savedTarget || selectedDviOnly)
                            Button(T("Refresh")) { m.refreshAudio() }
                                .disabled(m.busy)
                            Spacer()
                            Text(T("Saved: {0}", a.savedTarget == "auto" ? T("Auto") : T("Encoder {0}", a.savedTarget)))
                                .font(.caption).foregroundStyle(.secondary)
                        }
                        Text(T("Each audio-capable monitor also appears directly in macOS Sound settings and Control Center. Changes here switch the default route live without restarting (auto priority: third HDMI, second HDMI, second DisplayPort, main display)."))
                            .font(.caption).foregroundStyle(.secondary).fixedSize(horizontal: false, vertical: true)
                    }
                }.padding(4)
            }
            HStack {
                Text(L("Sınırlar: en fazla 4096x2304; AV1'de 12-bit, 4:4:4 ve superres, VP9'da profil 1 / 3 ve 12-bit işlemcide çözülür.", "Limits: at most 4096x2304; AV1 12-bit, 4:4:4 and superres, VP9 profile 1 / 3 and 12-bit are decoded on the CPU.")).font(.caption).foregroundStyle(.secondary)
                Spacer()
                Button(L("Yenile", "Refresh")) { m.refreshVideo() }
            }
        }
        .onAppear { m.refreshVideo() }
    }

    private func audioTargetTitle(_ t: AudioTarget) -> String {
        let kindText = t.kind == "hdmi" ? "HDMI" : "DisplayPort"
        let roleText: String
        switch t.role {
        case "main": roleText = T("Main")
        case "second": roleText = T("Second")
        case "third": roleText = T("Third")
        default: roleText = ""
        }
        let displayName = t.name.isEmpty ? kindText : t.name
        var details = [kindText]
        if !roleText.isEmpty { details.append(roleText) }
        details.append(T("enc {0}", t.encoder))
        return "\(displayName) (\(details.joined(separator: ", ")))"
    }

    private func audioTargetPickerLabel(_ t: AudioTarget) -> String {
        var label = audioTargetTitle(t)
        if t.active { label += " • " + T("Active") }
        if t.dviOnly { label += " — " + T("DVI mode") }
        return label
    }
}

struct StatusText: View {
    let ok: Bool; let text: String
    var body: some View {
        Label(text, systemImage: ok ? "checkmark.circle.fill" : "xmark.circle")
            .foregroundStyle(ok ? Color.green : Color.orange).lineLimit(2).textSelection(.enabled)
    }
}
