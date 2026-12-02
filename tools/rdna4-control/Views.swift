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
        Text("Sıcak nokta: \(m.hotspot.map { "\($0) °C" } ?? "–")")
        Text("Fan: \(m.fan.map { "\($0) rpm" } ?? "–")")
        Text("Busy boost: \(m.boostInForce ? "açık" : "kapalı")")
        if !m.pendingChanges.isEmpty { Text("Yeniden başlatma bekleyen: \(m.pendingChanges.joined(separator: ", "))") }
        Divider()
        Button("Pencereyi aç") { openWindow(id: "main"); NSApp.activate(ignoringOtherApps: true) }
        Button("Çıkış") { NSApp.terminate(nil) }
    }
}

struct MainView: View {
    @EnvironmentObject var m: Model
    var body: some View {
        VStack(spacing: 0) {
            TabView {
                MonitorView().tabItem { Label("İzleme", systemImage: "thermometer.medium") }
                FanView().tabItem { Label("Fan", systemImage: "fanblades") }
                PerformanceView().tabItem { Label("Performans", systemImage: "speedometer") }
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
                Label("Yeniden başlatma bekleyen: \(m.pendingChanges.joined(separator: ", "))", systemImage: "arrow.clockwise.circle").foregroundStyle(.orange)
                Button("Yeniden başlat…") { confirmRestart = true }
            }
        }
        .padding(.horizontal).padding(.vertical, 10)
        .background(.bar)
        .confirmationDialog("Mac şimdi yeniden başlatılsın mı?", isPresented: $confirmRestart) {
            Button("Yeniden başlat", role: .destructive) { Driver.restart() }
            Button("Vazgeç", role: .cancel) {}
        } message: { Text("Açık belgelerini kaydet. Kaydedilen ayarlar açılışta geçerli olur.") }
    }
}

// ---------------- Monitor ----------------
struct MonitorView: View {
    @EnvironmentObject var m: Model
    var body: some View {
        VStack(alignment: .leading, spacing: 16) {
            HStack(spacing: 16) {
                Gauge(title: "Sıcak nokta", value: m.hotspot.map { "\($0) °C" } ?? "–", tint: tempColor(m.hotspot))
                Gauge(title: "Fan", value: m.fan.map { "\($0) rpm" } ?? "–", tint: .blue)
                Gauge(title: "Busy boost", value: m.boostInForce ? "Açık" : "Kapalı", tint: m.boostInForce ? .green : .secondary)
            }
            Text("Son \(m.historySeconds / 60) dakika").font(.headline)
            Chart {
                ForEach(m.samples) { s in
                    LineMark(x: .value("Zaman", s.time), y: .value("°C", s.hotspotC), series: .value("Seri", "Sıcak nokta (°C)"))
                        .foregroundStyle(by: .value("Seri", "Sıcak nokta (°C)"))
                    LineMark(x: .value("Zaman", s.time), y: .value("°C", Double(s.fanRPM) / 40.0), series: .value("Seri", "Fan (rpm ÷ 40)"))
                        .foregroundStyle(by: .value("Seri", "Fan (rpm ÷ 40)"))
                }
            }
            .chartForegroundStyleScale(["Sıcak nokta (°C)": Color.red, "Fan (rpm ÷ 40)": Color.blue])
            .chartYScale(domain: 20...110)
            .frame(minHeight: 220)
            GroupBox("Sürücü") {
                Grid(alignment: .leading, horizontalSpacing: 16, verticalSpacing: 6) {
                    GridRow { Text("Çekirdek sürücüsü").foregroundStyle(.secondary); Text(m.kernelVersion) }
                    GridRow { Text("Metal sürücüsü").foregroundStyle(.secondary); Text(m.metalVersion) }
                    GridRow { Text("Boşta düzeltmesi").foregroundStyle(.secondary); Text(m.idleFix) }
                    GridRow { Text("GPU saat alt sınırı").foregroundStyle(.secondary); Text(m.gfxMinInForce) }
                    GridRow { Text("Fan (sürücünün raporu)").foregroundStyle(.secondary); Text(m.fanSettings.isEmpty ? "–" : m.fanSettings).lineLimit(2).textSelection(.enabled) }
                }.frame(maxWidth: .infinity, alignment: .leading).padding(4)
            }
            Text("Sıcak nokta = GPU çekirdeğinin en sıcak yeri (VRAM değil). Değerler saniyede bir, kartın kendi sensöründen okunur; GPU'ya yük bindirmez.")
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
                Text("Hazır ayarlar:")
                ForEach(FanCurve.presets, id: \.name) { p in
                    Button(p.name) {
                        if let c = p.curve { m.editCurve = c; m.message = p.note } else { m.message = p.note; m.saveAutomaticFan() }
                    }
                    .help(p.note)
                }
                Spacer()
                Text("Şu an geçerli: \(m.curveInForce?.nvramValue ?? "kartın kendi eğrisi")").font(.caption).foregroundStyle(.secondary)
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
                        LineMark(x: .value("°C", p.temp), y: .value("%", p.pwm), series: .value("E", "geçerli"))
                            .foregroundStyle(.gray.opacity(0.5)).lineStyle(StrokeStyle(lineWidth: 1, dash: [4, 3]))
                    }
                }
                if let t = m.hotspot {
                    RuleMark(x: .value("°C", t)).foregroundStyle(tempColor(t).opacity(0.6))
                        .annotation(position: .bottom, alignment: .leading) { Text("şu an \(t) °C").font(.caption2).foregroundStyle(tempColor(t)) }
                }
            }
            .chartXScale(domain: m.limits.tempMin...m.limits.tempMax)
            .chartYScale(domain: 0...100)
            .chartXAxisLabel("Sıcak nokta (°C)")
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
            Text("Noktaları sürükle ya da aşağıdan tek tek ayarla. Mavi = yeni eğri, gri kesikli = şu an geçerli olan.").font(.caption).foregroundStyle(.secondary)
            HStack(alignment: .top, spacing: 10) {
                ForEach(0..<FanCurve.pointCount, id: \.self) { i in
                    VStack(alignment: .leading, spacing: 4) {
                        Text("Nokta \(i + 1)").font(.caption).foregroundStyle(.secondary)
                        Stepper("\(m.editCurve.points[i].temp) °C", value: $m.editCurve.points[i].temp, in: m.limits.tempMin...m.limits.tempMax)
                        Stepper("%\(m.editCurve.points[i].pwm)", value: $m.editCurve.points[i].pwm, in: m.limits.pwmMin...m.limits.pwmMax)
                    }
                    .padding(8).background(RoundedRectangle(cornerRadius: 8).fill(.quaternary.opacity(0.4)))
                }
            }
            HStack {
                if let problem { Label(problem, systemImage: "exclamationmark.triangle").foregroundStyle(.red) }
                else { Label("Eğri sürücünün kurallarına uygun.", systemImage: "checkmark.circle").foregroundStyle(.green) }
                Spacer()
                Toggle("Fanlar hiç durmasın", isOn: Binding(get: { !(m.zeroSaved ?? m.zeroInForce ?? true) },
                                                             set: { m.saveZero(fansMayStop: !$0) }))
                Button("Eğriyi kaydet") { m.saveCurve() }.keyboardShortcut(.defaultAction).disabled(problem != nil || m.busy)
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
                    Text("Açık: uygulamalar GPU'yu kullanırken (100 ms'de en az 12 ms) kart dinlenmeye geçmez, saat en yüksekte kalır. En yüksek puan ve FPS, ama tarayıcıda video ya da pencere çizimi bile kartı ~120-135 W'a ve 64-68 °C'ye çıkarır. Kapalı: kart yüke göre yavaşlar, aynı işlerde ~55 W / ~50-57 °C, fan sessiz; ağır oyunlarda FPS biraz düşebilir. Kart gerçekten boştayken iki durumda da ~50-60 W.")
                        .font(.callout).foregroundStyle(.secondary).fixedSize(horizontal: false, vertical: true)
                    Text("Şu an: \(m.boostInForce ? "açık" : "kapalı") · kaydedilen: \(m.boostSaved ? "açık" : "kapalı")").font(.caption)
                }.padding(6)
            }
            GroupBox {
                VStack(alignment: .leading, spacing: 8) {
                    Text("GPU saat alt sınırı").font(.headline)
                    Toggle("Alt sınır kullan", isOn: $gfxMinOn)
                    HStack {
                        Slider(value: $gfxMin, in: 300...2000, step: 100).disabled(!gfxMinOn)
                        Text(gfxMinOn ? "\(Int(gfxMin)) MHz" : "kapalı").monospacedDigit().frame(width: 80, alignment: .trailing)
                    }
                    Text("Kartın GPU saati bu değerin altına inmez: pencere açma/kapama gibi kısa işler daha akıcı başlar, boşta güç biraz artar. Sürücünün izin verdiği aralık 300–2000 MHz.")
                        .font(.callout).foregroundStyle(.secondary).fixedSize(horizontal: false, vertical: true)
                    HStack {
                        Text("Şu an: \(m.gfxMinInForce) · kaydedilen: \(m.gfxMinSaved.map { "\($0) MHz" } ?? "kapalı")").font(.caption)
                        Spacer()
                        Button("Kaydet") { m.saveGfxMin(gfxMinOn ? Int(gfxMin) : nil) }.disabled(m.busy)
                    }
                }.padding(6)
            }
            Text("Overclock, undervolt ve güç limiti yok: çekirdek sürücüsü çalışırken güç çipine ayar göndermeyi tasarım gereği reddediyor. Buradaki tüm ayarlar yeniden başlatınca geçerli olur.")
                .font(.caption).foregroundStyle(.secondary)
            Spacer()
        }
        .onAppear { if let g = m.gfxMinSaved { gfxMin = Double(g); gfxMinOn = true } else { gfxMinOn = false } }
    }
}

// ---------------- Video (read only) ----------------
struct VideoView: View {
    @EnvironmentObject var m: Model
    var body: some View {
        let v = m.video
        VStack(alignment: .leading, spacing: 16) {
            GroupBox("AV1 / VP9 donanım çözme") {
                Grid(alignment: .leading, horizontalSpacing: 16, verticalSpacing: 6) {
                    GridRow {
                        Text("Donanımla AV1 (VideoToolbox)").foregroundStyle(.secondary)
                        StatusText(ok: v.hardwareAV1, text: v.hardwareAV1 ? "var" : "yok (AV1 videolar işlemcide çözülür)")
                    }
                    GridRow {
                        Text("AV1 eklentisi").foregroundStyle(.secondary)
                        StatusText(ok: v.av1Plugin != nil, text: v.av1Plugin.map { "kurulu, sürüm \($0)" } ?? "kurulu değil (\(Driver.av1PluginPath))")
                    }
                    GridRow {
                        Text("Metal for Safari").foregroundStyle(.secondary)
                        StatusText(ok: v.safariMetal, text: (v.safariMetal ? "açık: " : "kapalı: ") + v.safariReason)
                    }
                    GridRow {
                        Text("Video sürücüsü Safari için").foregroundStyle(.secondary)
                        StatusText(ok: v.safariVideo, text: (v.safariVideo ? "açık: " : "kapalı: ") + v.safariVideoReason)
                    }
                    GridRow {
                        Text("authenticated-root").foregroundStyle(.secondary)
                        Text(v.authRootDisabled.map { $0 ? "kapalı (eklenti ve Safari düzeltmesi kurulabilir)" : "açık (sistem birimine yazılamaz: eklenti ve Safari düzeltmesi kurulamaz)" } ?? "?")
                    }
                }.frame(maxWidth: .infinity, alignment: .leading).padding(4)
            }
            Text("Eklenti ve Safari düzeltmesi sistem biriminde durur; kurulum programı bunları yalnızca authenticated-root kapalıyken (isteğe bağlı) kurar. O zaman Safari AV1, VP9 (YouTube canlı yayınları dahil) ve H.264 / HEVC'yi kartta çözer. Yoksa AV1 işlemcide çözülür, Safari yazılımla çizer ve VP9 / H.264 / HEVC'yi yazılımla çözer.")
                .font(.caption).foregroundStyle(.secondary).fixedSize(horizontal: false, vertical: true)
            GroupBox {
                VStack(alignment: .leading, spacing: 8) {
                    Text("YouTube'da AV1").font(.headline)
                    Text("Safari: hiçbir şey gerekmez. YouTube AV1'i (ya da VP9'u) kendisi gönderir; AV1, VP9 ve H.264 / HEVC kartta çözülür.\nEdge / Chrome: YouTube VP9 gönderir (o da kartta donanımla çözülür). Kullanıcı betiği yalnızca YouTube'un AV1 göndermesi içindir: Tampermonkey eklentisini kur, eklenti sayfasında (Edge: edge://extensions, Chrome: chrome://extensions) -> Tampermonkey -> Ayrıntılar -> \"Allow user scripts\" (Kullanıcı betiklerine izin ver) aç, sonra aşağıdaki düğmeye bas ve Tampermonkey'nin açtığı sayfada Yükle'ye bas.\nYouTube canlı yayınlarında AV1 yoktur, VP9 kalır (o da kartta).\nKontrol: videoya sağ tık -> Stats for nerds -> Codecs satırında av01 (ya da vp09).")
                        .font(.callout).foregroundStyle(.secondary).fixedSize(horizontal: false, vertical: true)
                    HStack {
                        Button("Edge/Chrome için YouTube AV1 yardımcısını kur") { m.openYouTubeAV1Helper() }
                        Spacer()
                    }
                    Text("Betiği varsayılan tarayıcıda açar (GitHub, tools/youtube-av1). Betik, AV1 ayrıştırıcısı ve eklenti yapısı github.com/wh0ami7/vcn-video-decoders'tan (MIT, DrogaBox & Izzy).")
                        .font(.caption).foregroundStyle(.secondary).fixedSize(horizontal: false, vertical: true)
                }.padding(6)
            }
            HStack {
                Text("Sınırlar: en fazla 4096x2304; AV1'de 12-bit, 4:4:4 ve superres, VP9'da profil 1 / 3 ve 12-bit işlemcide çözülür.").font(.caption).foregroundStyle(.secondary)
                Spacer()
                Button("Yenile") { m.refreshVideo() }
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
