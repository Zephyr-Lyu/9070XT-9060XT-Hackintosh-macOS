// AdobeWatch: Adobe servislerini sadece bir Adobe uygulaması açıkken çalıştırır.
// Bir Adobe uygulaması açılınca servisleri başlatır; son Adobe uygulaması kapanınca
// 10 sn bekler, sonra tüm Adobe süreçlerini kapatır ve servisleri tekrar kapatır.
import AppKit

let uid = getuid()
let userLabels = ["com.adobe.AdobeCreativeCloud", "com.adobe.ccxprocess", "com.adobe.GC.AGM", "com.adobe.GC.Scheduler-1.0"]
let startLabels = ["com.adobe.AdobeCreativeCloud"]           // girişte Adobe'nin kendisi bunu başlatıyordu
let plistFor = ["com.adobe.AdobeCreativeCloud": "/Library/LaunchAgents/com.adobe.AdobeCreativeCloud.plist"]
let finderExt = ["com.adobe.acc.anc.AdobeCreativeCloud.AdobeContextMenuExtension", "com.adobe.accmac.ACCFinderSync"]
let killPaths = ["/Library/Application Support/Adobe/", "/Applications/Utilities/Adobe", "/Applications/Adobe ", "/Library/Application Support/Adobe/Adobe Desktop Common/"]
let apps: [(String, String)] = [
    ("Photoshop", "/Applications/Adobe Photoshop 2027/Adobe Photoshop 2027.app"),
    ("Premiere Pro", "/Applications/Adobe Premiere Pro 2026/Adobe Premiere Pro 2026.app"),
    ("Media Encoder", "/Applications/Adobe Media Encoder 2026/Adobe Media Encoder 2026.app"),
    ("Creative Cloud", "/Applications/Utilities/Adobe Creative Cloud/ACC/Creative Cloud.app"),
]
let logURL = URL(fileURLWithPath: NSHomeDirectory() + "/Library/Logs/AdobeWatch.log")

func log(_ s: String) {
    let line = "\(Date()) \(s)\n"
    if let h = try? FileHandle(forWritingTo: logURL) { h.seekToEndOfFile(); h.write(line.data(using: .utf8)!); try? h.close() }
    else { try? line.write(to: logURL, atomically: true, encoding: .utf8) }
}

@discardableResult func run(_ path: String, _ args: [String]) -> Int32 {
    let p = Process(); p.executableURL = URL(fileURLWithPath: path); p.arguments = args
    p.standardOutput = FileHandle.nullDevice; p.standardError = FileHandle.nullDevice
    do { try p.run(); p.waitUntilExit(); return p.terminationStatus } catch { return -1 }
}

func isAdobeApp(_ a: NSRunningApplication) -> Bool {
    guard let b = a.bundleIdentifier, b.hasPrefix("com.adobe."), a.processIdentifier != getpid() else { return false }
    // An Adobe app that is still starting has no Dock icon yet (activation policy not .regular): it counts as open too, or a
    // cleanup that runs while it starts would kill it. Only apps in /Applications/Adobe * count this way (not Creative Cloud's
    // background helpers, which live in /Applications/Utilities,
    // nor helpers nested inside an app bundle).
    if a.activationPolicy == .regular { return true }
    // the app bundle itself only, not helpers nested inside it (Adobe Crash Processor stays running after the app quits)
    let path = a.bundleURL?.path ?? ""
    return path.hasPrefix("/Applications/Adobe ") && !path.contains("/Contents/")
}

func adobePids() -> [pid_t] {
    let p = Process(); p.executableURL = URL(fileURLWithPath: "/bin/ps"); p.arguments = ["-axo", "pid=,uid=,command="]
    let pipe = Pipe(); p.standardOutput = pipe
    guard (try? p.run()) != nil else { return [] }
    let data = pipe.fileHandleForReading.readDataToEndOfFile(); p.waitUntilExit()
    var out: [pid_t] = []
    for line in String(decoding: data, as: UTF8.self).split(separator: "\n") {
        let parts = line.split(separator: " ", maxSplits: 2, omittingEmptySubsequences: true)
        guard parts.count == 3, let pid = pid_t(parts[0]), let u = UInt32(parts[1]), u == uid, pid != getpid() else { continue }
        let cmd = String(parts[2])
        if killPaths.contains(where: { cmd.hasPrefix($0) }) { out.append(pid) }
    }
    return out
}

func startServices(skipCC: Bool) {
    // Creative Cloud ve diğer giriş servisleri hiç başlatılmaz (kullanıcı isteği, 23 Kasım):
    // etiketler kalıcı olarak kapalı kalır. Creative Cloud sadece kullanıcı tıklayınca açılır.
    // Adobe uygulamaları kendi ihtiyaç duyduğu servisleri (Desktop Service, IPC Broker) kendisi başlatır.
    log("Adobe uygulaması açık: Finder uzantıları açılıyor")
    for e in finderExt { run("/usr/bin/pluginkit", ["-e", "use", "-i", e]) }
}

func stopServices() {
    log("servisler kapanıyor")
    for a in NSWorkspace.shared.runningApplications where (a.bundleIdentifier ?? "").hasPrefix("com.adobe.") && a.processIdentifier != getpid() {
        a.terminate()
    }
    for e in finderExt { run("/usr/bin/pluginkit", ["-e", "ignore", "-i", e]) }
    for l in userLabels {
        run("/bin/launchctl", ["bootout", "gui/\(uid)/\(l)"])
        run("/bin/launchctl", ["disable", "gui/\(uid)/\(l)"])
    }
    Thread.sleep(forTimeInterval: 4)
    for p in adobePids() { kill(p, SIGTERM) }
    Thread.sleep(forTimeInterval: 3)
    let left = adobePids()
    for p in left { kill(p, SIGKILL) }
    log("kapatıldı, zorla kapatılan: \(left.count)")
}


func anyAdobeApp() -> Bool { NSWorkspace.shared.runningApplications.contains(where: isAdobeApp) }

final class Watcher: NSObject {
    let q = DispatchQueue(label: "adobewatch")
    var active = false          // servisler açık mı
    var pendingStop: DispatchWorkItem?
    var stopping = false        // kapatma sürerken (ve 5 sn sonrasına kadar) açılmaları yok say

    func start() {
        let nc = NSWorkspace.shared.notificationCenter
        nc.addObserver(self, selector: #selector(launched(_:)), name: NSWorkspace.didLaunchApplicationNotification, object: nil)
        nc.addObserver(self, selector: #selector(changed(_:)), name: NSWorkspace.didTerminateApplicationNotification, object: nil)
        nc.addObserver(self, selector: #selector(changed(_:)), name: NSWorkspace.didActivateApplicationNotification, object: nil)
        // Creative Cloud penceresi kapanınca uygulama "arka plan" olur: bunu da yakala
        Timer.scheduledTimer(withTimeInterval: 15, repeats: true) { _ in self.check() }
        log("izleyici başladı")
        if anyAdobeApp() { active = true; log("açık Adobe uygulaması var, servisler açık sayıldı") }
        else { q.async { self.doStop(reason: "açılışta temizlik") } }
    }

    @objc func launched(_ n: Notification) {
        guard let a = n.userInfo?[NSWorkspace.applicationUserInfoKey] as? NSRunningApplication,
              (a.bundleIdentifier ?? "").hasPrefix("com.adobe.") else { return }
        if isAdobeApp(a) { pendingStop?.cancel(); pendingStop = nil }     // a cleanup scheduled before this launch must not run
        DispatchQueue.main.asyncAfter(deadline: .now() + 1) { self.check() }
        DispatchQueue.main.asyncAfter(deadline: .now() + 5) { self.check() }
    }

    @objc func changed(_ n: Notification) { check() }

    func check() {
        if stopping { return }
        let open = NSWorkspace.shared.runningApplications.filter(isAdobeApp)
        if !open.isEmpty {
            pendingStop?.cancel(); pendingStop = nil
            if !active {
                active = true
                let onlyCC = open.allSatisfy { $0.bundleIdentifier == "com.adobe.acc.AdobeCreativeCloud" }
                log("açıldı: " + open.map { $0.localizedName ?? "?" }.joined(separator: ", "))
                q.async { startServices(skipCC: onlyCC) }
            }
            return
        }
        guard active, pendingStop == nil else { return }
        let w = DispatchWorkItem { [weak self] in
            guard let self = self else { return }
            self.pendingStop = nil
            if anyAdobeApp() { return }
            self.active = false
            self.stopping = true
            self.q.async {
                self.doStop(reason: "son Adobe uygulaması kapandı")
                DispatchQueue.main.asyncAfter(deadline: .now() + 5) { self.stopping = false; self.check() }
            }
        }
        pendingStop = w
        DispatchQueue.main.asyncAfter(deadline: .now() + 10, execute: w)
    }

    func doStop(reason: String) {
        log(reason)
        // durdururken bir Adobe uygulaması açılırsa öldürme
        var stillIdle = true
        DispatchQueue.main.sync { stillIdle = !anyAdobeApp() }
        if !stillIdle { log("vazgeçildi: yeni Adobe uygulaması açık"); DispatchQueue.main.async { self.active = true }; return }
        stopServices()
    }
}

let app = NSApplication.shared
app.setActivationPolicy(.prohibited)
if CommandLine.arguments.contains("--stop") { stopServices(); exit(0) }
let w = Watcher()
w.start()
app.run()
