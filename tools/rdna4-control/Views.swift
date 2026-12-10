// Views.swift - the window (Monitor / Fan / Performance / Video) and the menu bar item.
import SwiftUI
import Charts

@main
struct RDNA4ControlApp: App {
    @StateObject private var model = Model()
    var body: some Scene {
        WindowGroup("RDNA4 Control", id: "main") {
            MainView().environmentObject(model).frame(minWidth: 760, minHeight: 600)
        }
        .windowResizability(.contentMinSize)
        MenuBarExtra {
            MenuContent().environmentObject(model)
        } label: {
            Text(model.hotspot.map { "\($0)° · \(model.fan ?? 0)" } ?? "GPU")
        }
    }
}

struct MenuContent: View {
    @EnvironmentObject var m: Model
    @Environment(\.openWindow) private var openWindow
    var body: some View {
        Text("Hot spot: \(m.hotspot.map { "\($0) °C" } ?? "–")")
        Text("Fan: \(m.fan.map { "\($0) rpm" } ?? "–")")
        Text("Busy boost: \(m.boostInForce ? "on" : "off")")
        if !m.pendingChanges.isEmpty { Text("Waiting for a restart: \(m.pendingChanges.joined(separator: ", "))") }
        Divider()
        Button("Open window") { openWindow(id: "main"); NSApp.activate(ignoringOtherApps: true) }
        Button("Quit") { NSApp.terminate(nil) }
    }
}

struct MainView: View {
    @EnvironmentObject var m: Model
    var body: some View {
        VStack(spacing: 0) {
            TabView {
                MonitorView().tabItem { Label("Monitor", systemImage: "thermometer.medium") }
                FanView().tabItem { Label("Fan", systemImage: "fanblades") }
                PerformanceView().tabItem { Label("Performance", systemImage: "speedometer") }
                VideoView().tabItem { Label("Video", systemImage: "play.rectangle") }
            }
            .padding()
            FooterView()
        }
    }
}

struct FooterView: View {
    @EnvironmentObject var m: Model
    @State private var confirmRestart = false
    var body: some View {
        HStack(spacing: 12) {
            if let msg = m.message { Text(msg).foregroundStyle(.secondary).lineLimit(2) }
            Spacer()
            if !m.pendingChanges.isEmpty {
                Label("Waiting for a restart: \(m.pendingChanges.joined(separator: ", "))", systemImage: "arrow.clockwise.circle").foregroundStyle(.orange)
                Button("Restart…") { confirmRestart = true }
            }
        }
        .padding(.horizontal).padding(.vertical, 10)
        .background(.bar)
        .confirmationDialog("Restart the Mac now?", isPresented: $confirmRestart) {
            Button("Restart", role: .destructive) { Driver.restart() }
            Button("Cancel", role: .cancel) {}
        } message: { Text("Save your open documents. Saved settings take effect at startup.") }
    }
}

// ---------------- Monitor ----------------
struct MonitorView: View {
    @EnvironmentObject var m: Model
    var body: some View {
        VStack(alignment: .leading, spacing: 16) {
            HStack(spacing: 16) {
                Gauge(title: "Hot spot", value: m.hotspot.map { "\($0) °C" } ?? "–", tint: tempColor(m.hotspot))
                Gauge(title: "Fan", value: m.fan.map { "\($0) rpm" } ?? "–", tint: .blue)
                Gauge(title: "Busy boost", value: m.boostInForce ? "On" : "Off", tint: m.boostInForce ? .green : .secondary)
            }
            Text("Last \(m.historySeconds / 60) minutes").font(.headline)
            Chart {
                ForEach(m.samples) { s in
                    LineMark(x: .value("Time", s.time), y: .value("°C", s.hotspotC), series: .value("Series", "Hot spot (°C)"))
                        .foregroundStyle(by: .value("Series", "Hot spot (°C)"))
                    LineMark(x: .value("Time", s.time), y: .value("°C", Double(s.fanRPM) / 40.0), series: .value("Series", "Fan (rpm ÷ 40)"))
                        .foregroundStyle(by: .value("Series", "Fan (rpm ÷ 40)"))
                }
            }
            .chartForegroundStyleScale(["Hot spot (°C)": Color.red, "Fan (rpm ÷ 40)": Color.blue])
            .chartYScale(domain: 20...110)
            .frame(minHeight: 220)
            GroupBox("Driver") {
                Grid(alignment: .leading, horizontalSpacing: 16, verticalSpacing: 6) {
                    GridRow { Text("Kernel driver").foregroundStyle(.secondary); Text(m.kernelVersion) }
                    GridRow { Text("Metal driver").foregroundStyle(.secondary); Text(m.metalVersion) }
                    GridRow { Text("Idle fix").foregroundStyle(.secondary); Text(m.idleFix) }
                    GridRow { Text("GPU clock floor").foregroundStyle(.secondary); Text(m.gfxMinInForce) }
                    GridRow { Text("Fan (driver report)").foregroundStyle(.secondary); Text(m.fanSettings.isEmpty ? "–" : m.fanSettings).lineLimit(2).textSelection(.enabled) }
                }.frame(maxWidth: .infinity, alignment: .leading).padding(4)
            }
            Text("Hot spot = the hottest point of the GPU die (not VRAM). Read once a second from the card's own sensor; it puts no load on the GPU.")
                .font(.caption).foregroundStyle(.secondary)
        }
    }
}

func tempColor(_ t: Int?) -> Color {
    guard let t else { return .secondary }
    return t >= 90 ? .red : t >= 80 ? .orange : .green
}

struct Gauge: View {
    let title: String; let value: String; let tint: Color
    var body: some View {
        VStack(alignment: .leading, spacing: 4) {
            Text(title).font(.caption).foregroundStyle(.secondary)
            Text(value).font(.system(size: 30, weight: .semibold, design: .rounded)).foregroundStyle(tint).monospacedDigit()
        }
        .frame(maxWidth: .infinity, alignment: .leading)
        .padding(12)
        .background(RoundedRectangle(cornerRadius: 10).fill(.quaternary.opacity(0.5)))
    }
}

// ---------------- Fan ----------------
struct FanView: View {
    @EnvironmentObject var m: Model
    @State private var dragIndex: Int? = nil
    var body: some View {
        let problem = m.editCurve.problem(m.limits)
        VStack(alignment: .leading, spacing: 12) {
            HStack {
                Text("Presets:")
                ForEach(FanCurve.presets, id: \.name) { p in
                    Button(p.name) {
                        if let c = p.curve { m.editCurve = c; m.message = p.note } else { m.message = p.note; m.saveAutomaticFan() }
                    }
                    .help(p.note)
                }
                Spacer()
                Text("In force now: \(m.curveInForce?.nvramValue ?? "the card's own curve")").font(.caption).foregroundStyle(.secondary)
            }
            Chart {
                ForEach(Array(m.editCurve.points.enumerated()), id: \.offset) { i, p in
                    LineMark(x: .value("°C", p.temp), y: .value("%", p.pwm), series: .value("E", "yeni"))
                        .foregroundStyle(.blue)
                    PointMark(x: .value("°C", p.temp), y: .value("%", p.pwm))
                        .symbolSize(dragIndex == i ? 260 : 160).foregroundStyle(.blue)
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
                        .annotation(position: .bottom, alignment: .leading) { Text("now \(t) °C").font(.caption2).foregroundStyle(tempColor(t)) }
                }
            }
            .chartXScale(domain: m.limits.tempMin...m.limits.tempMax)
            .chartYScale(domain: 0...100)
            .chartXAxisLabel("Hot spot (°C)")
            .chartYAxisLabel("Fan (%)")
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
            .frame(minHeight: 260)
            Text("Drag the points or set them one by one below. Blue = new curve, grey dashed = the one in force now.").font(.caption).foregroundStyle(.secondary)
            HStack(alignment: .top, spacing: 10) {
                ForEach(0..<FanCurve.pointCount, id: \.self) { i in
                    VStack(alignment: .leading, spacing: 4) {
                        Text("Point \(i + 1)").font(.caption).foregroundStyle(.secondary)
                        Stepper("\(m.editCurve.points[i].temp) °C", value: $m.editCurve.points[i].temp, in: m.limits.tempMin...m.limits.tempMax)
                        Stepper("%\(m.editCurve.points[i].pwm)", value: $m.editCurve.points[i].pwm, in: m.limits.pwmMin...m.limits.pwmMax)
                    }
                    .padding(8).background(RoundedRectangle(cornerRadius: 8).fill(.quaternary.opacity(0.4)))
                }
            }
            HStack {
                if let problem { Label(problem, systemImage: "exclamationmark.triangle").foregroundStyle(.red) }
                else { Label("The curve meets the driver's rules.", systemImage: "checkmark.circle").foregroundStyle(.green) }
                Spacer()
                Toggle("Fans never stop", isOn: Binding(get: { !(m.zeroSaved ?? m.zeroInForce ?? true) },
                                                             set: { m.saveZero(fansMayStop: !$0) }))
                Button("Save curve") { m.saveCurve() }.keyboardShortcut(.defaultAction).disabled(problem != nil || m.busy)
            }
        }
    }
}

// ---------------- Performance ----------------
struct PerformanceView: View {
    @EnvironmentObject var m: Model
    @State private var gfxMin: Double = 1500
    @State private var gfxMinOn = true
    var body: some View {
        VStack(alignment: .leading, spacing: 16) {
            GroupBox {
                VStack(alignment: .leading, spacing: 8) {
                    Toggle(isOn: Binding(get: { m.boostSaved }, set: { m.saveBoost($0) })) {
                        Text("Busy boost").font(.headline)
                    }.toggleStyle(.switch).disabled(m.busy)
                    Text("On: while apps use the GPU (at least 12 ms in every 100 ms) the card does not drop into its rest state and the clock stays at the top. Highest scores and FPS, but even browser video or window drawing takes the card to ~120-135 W and 64-68 °C. Off: the card slows down with the load, ~55 W / ~50-57 °C for the same work, fan quiet; heavy games may lose a little FPS. With the card truly idle both use ~50-60 W.")
                        .font(.callout).foregroundStyle(.secondary).fixedSize(horizontal: false, vertical: true)
                    Text("Now: \(m.boostInForce ? "on" : "off") · saved: \(m.boostSaved ? "on" : "off")").font(.caption)
                }.padding(6)
            }
            GroupBox {
                VStack(alignment: .leading, spacing: 8) {
                    Text("GPU clock floor").font(.headline)
                    Toggle("Use a floor", isOn: $gfxMinOn)
                    HStack {
                        Slider(value: $gfxMin, in: 300...2000, step: 100).disabled(!gfxMinOn)
                        Text(gfxMinOn ? "\(Int(gfxMin)) MHz" : "off").monospacedDigit().frame(width: 80, alignment: .trailing)
                    }
                    Text("The GPU clock never drops below this value: short jobs such as opening / closing windows start more smoothly; idle power rises a little. The driver allows 300–2000 MHz.")
                        .font(.callout).foregroundStyle(.secondary).fixedSize(horizontal: false, vertical: true)
                    HStack {
                        Text("Now: \(m.gfxMinInForce) · saved: \(m.gfxMinSaved.map { "\($0) MHz" } ?? "off")").font(.caption)
                        Spacer()
                        Button("Save") { m.saveGfxMin(gfxMinOn ? Int(gfxMin) : nil) }.disabled(m.busy)
                    }
                }.padding(6)
            }
            Text("No overclock, undervolt or power limit: by design the kernel driver refuses to send settings to the power chip while it runs. Every setting here takes effect after a restart.")
                .font(.caption).foregroundStyle(.secondary)
            Spacer()
        }
        .onAppear { if let g = m.gfxMinSaved { gfxMin = Double(g); gfxMinOn = true } else { gfxMinOn = false } }
    }
}

// ---------------- Video (read only) ----------------
/// The Video tab is in English (read by testers worldwide); the Turkish text is kept beside it for reference.
func L(_ tr: String, _ en: String) -> String { en }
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
                        Text("Metal for Safari").foregroundStyle(.secondary)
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
            HStack {
                Text(L("Sınırlar: en fazla 4096x2304; AV1'de 12-bit, 4:4:4 ve superres, VP9'da profil 1 / 3 ve 12-bit işlemcide çözülür.", "Limits: at most 4096x2304; AV1 12-bit, 4:4:4 and superres, VP9 profile 1 / 3 and 12-bit are decoded on the CPU.")).font(.caption).foregroundStyle(.secondary)
                Spacer()
                Button(L("Yenile", "Refresh")) { m.refreshVideo() }
            }
            Spacer()
        }
        .onAppear { m.refreshVideo() }
    }
}

struct StatusText: View {
    let ok: Bool; let text: String
    var body: some View {
        Label(text, systemImage: ok ? "checkmark.circle.fill" : "xmark.circle")
            .foregroundStyle(ok ? Color.green : Color.orange).lineLimit(2).textSelection(.enabled)
    }
}
