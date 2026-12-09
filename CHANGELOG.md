# Changelog

What changed for users in each release. Downloads and the full notes of every release (also the ones not listed
here) are on the [Releases](https://github.com/ekremx25/9070XT-9060XT-Hackintosh-macOS/releases) page.

## 0.1.3 (2026-12-09)

**The same driver, rebuilt from reorganised sources**: nothing on screen changes. The kernel driver (0.1.158) and the Metal
driver (286) are built from sources split into smaller files (4 and 21); compared with 0.1.2 they have the same classes, methods,
symbols and data. The Metal debug **recording** switches (frame dump, pixel probe, pass timing, command-buffer log, shader dump) now
need a switch file made by root (`sudo touch`); switches that turn a feature off work as before. The installer refuses to write
to the system volume when its mount point is missing. Every host test runs again (`make test`); the card test suite is in `tests/card`, the old `port-0.0.982` folder in `archive/`.

**Türkçe:** **Aynı sürücü, yeniden düzenlenmiş kaynaklardan derlendi**: ekranda bir şey değişmez. Kernel sürücüsü (0.1.158) ve
Metal sürücüsü (286) küçük dosyalara bölünmüş kaynaklardan derlendi (4 ve 21); 0.1.2 ile karşılaştırıldığında sınıflar,
metotlar, adlar ve veriler aynı. Metal **kayıt** anahtarları (kare kaydı, piksel ölçümü, geçiş süresi, komut günlüğü, shader dökümü) artık root'un
oluşturduğu bir dosya ister (`sudo touch`); bir özelliği kapatan anahtarlar eskisi gibi çalışır. Kurulum programı, sistem biriminin
bağlama noktası yoksa sisteme yazmaz. Bütün testler yeniden çalışıyor (`make test`); kart testleri `tests/card`, eski `port-0.0.982` klasörü `archive/` altında.

## 0.1.2 (2026-12-08)

**HDR off really returns the monitor to SDR** (the driver tells the monitor "SDR" for 2 seconds before the HDR packet stops; some monitors stayed in their HDR look with odd contrast), a **third display** on the RX 9070 / 9070 XT (main + second monitor on DisplayPort + a monitor on HDMI: three displays are supported; the HDMI monitor is driven at 1920 x 1080, 60 Hz, and with three displays the main display keeps its boot mode; old behaviour: `sudo nvram navi48-nohdmi3=1`) and **rotation for the second display**. Kernel 0.1.158, Navi48Accel 0.0.25. Already on 0.1.1 / 0.1.0: RDNA4 Install -> Update, restart once.

**Türkçe:** **HDR kapatılınca monitör gerçekten SDR'ye döner** (sürücü, HDR paketi durmadan önce 2 saniye boyunca monitöre "SDR" bildirir; bazı monitörler tuhaf kontrastla HDR görünümünde kalıyordu), RX 9070 / 9070 XT'de **üçüncü ekran** (DisplayPort'ta ana + ikinci monitör + HDMI'da bir monitör: üç ekran desteklenir; HDMI monitör 1920 x 1080, 60 Hz ile sürülür, üç ekranda ana ekran açılıştaki modunda kalır; eski davranış: `sudo nvram navi48-nohdmi3=1`) ve **ikinci ekranda döndürme**. Çekirdek 0.1.158, Navi48Accel 0.0.25. 0.1.1 / 0.1.0 kuruluysa: RDNA4 Install -> Update, bir kez yeniden başlatın.

## 0.1.1 (2026-12-08)

**HDR on every DisplayPort monitor that offers it**, not only on the reference 4K monitor: the **second display** gets its own High Dynamic Range switch (checked on an RX 9070 XT with a DisplayHDR 400 monitor), and **any main monitor** on DisplayPort gets HDR10 modes on its own rate list. The monitor's EDID must announce HDR10; HDMI monitors: not yet. Kernel 0.1.154, RDNA4FB 0.0.60, Navi48Accel 0.0.24. Already on 0.1.0: RDNA4 Install -> Update, restart once.

**Türkçe:** **HDR'yi sunan her DisplayPort monitörde HDR**, yalnızca referans 4K monitörde değil: **ikinci ekran** kendi Yüksek Dinamik Aralık anahtarını alır (RX 9070 XT'de DisplayHDR 400 bir monitörle denendi), DisplayPort'taki **her ana monitör** kendi hız listesinde HDR10 kiplerini alır. Monitörün EDID'i HDR10 bildirmeli; HDMI monitörler: henüz yok. Çekirdek 0.1.154, RDNA4FB 0.0.60, Navi48Accel 0.0.24. 0.1.0 kuruluysa: RDNA4 Install -> Update, bir kez yeniden başlatın.

## 0.1.0 (2026-12-08)

(the first release without "rc") **YouTube / browser AV1 video that stuttered or dropped to 480p** is fixed (plug-in 0.2.2 decodes AV1 "intra block copy" pictures instead of refusing them). **The card's real name in Metal** (an RX 9060 XT no longer shows as "RX 9070 XT", Metal 286). The aerial wallpaper / screen saver gets the card. **RX 9060 XT sleep problems fixed:** real sleep and wake work on an RX 9060 XT (tester: three sleeps in a row in one boot, each wake ~3.5 s; kernel 0.1.152 / 0.1.153). Off by default; turn it on with `sudo nvram navi48-s3=2 navi48-s3foreign=1` and restart (`navi48-s3=1` = one boot only). Also an opt-in for an RX 9070 / 9070 XT whose main monitor is not the reference 4K one (`sudo nvram navi48-s3foreign=1`). Details: READ FIRST on the DMG.

**Türkçe:** ("rc" olmayan ilk sürüm) **YouTube / tarayıcıda takılan ya da 480p'ye düşen AV1 video** düzeldi (eklenti 0.2.2, AV1 "intra block copy" karelerini reddetmek yerine kartta çözer). **Metal'de kartın gerçek adı** (RX 9060 XT artık "RX 9070 XT" görünmez, Metal 286). Hareketli duvar kâğıdı / ekran koruyucu kartı kullanır. **RX 9060 XT uyku sorunları giderildi:** RX 9060 XT gerçek uykuya girip uyanıyor (test: aynı açılışta art arda 3 uyku, her uyanış ~3,5 sn; çekirdek 0.1.152 / 0.1.153). Varsayılan kapalı; açmak için `sudo nvram navi48-s3=2 navi48-s3foreign=1` yazıp yeniden başlatın (`navi48-s3=1` = yalnızca bir açılış). Ayrıca ana monitörü referans 4K olmayan RX 9070 / 9070 XT için isteğe bağlı anahtar (`sudo nvram navi48-s3foreign=1`). Ayrıntı: DMG'deki READ FIRST.

## 0.1.0-rc7n (2026-12-07)

**Variable refresh rate (VRR / Adaptive-Sync / FreeSync)** on every DisplayPort monitor that offers it, main and second display, detected from the monitor itself: turn Adaptive-Sync on in the monitor's menu, then System Settings > Displays > Refresh Rate > "Variable (48-160 Hertz)". **WindowServer first:** the desktop's GPU work has the top queue priority, so a busy game keeps it waiting less (worst wait 104 -> 40 ms). Kernel 0.1.151, RDNA4FB 0.0.59, Navi48Accel 0.0.23. HDMI VRR: not yet.

**Türkçe:** **Değişken yenileme hızı (VRR / Adaptive-Sync / FreeSync)**: destekleyen her DisplayPort monitörde, ana ve ikinci ekranda, monitörden kendisi algılanır: monitörün menüsünde Adaptive-Sync'i açın, sonra Sistem Ayarları > Ekranlar > Yenileme hızı > "Değişken (48-160 Hertz)". **Önce WindowServer:** masaüstünün GPU işi en yüksek kuyruk önceliğinde, ağır bir oyun onu daha az bekletir (en kötü bekleme 104 -> 40 ms). HDMI'da VRR henüz yok.

## 0.1.0-rc7m (2026-12-07)

**League of Legends draws correctly** (Metal 285): pipeline reflection now lists the vertex-descriptor buffers (`vertexBuffer.N`) as Apple's driver does, so the game no longer switches its vertex inputs off. Off: `/private/tmp/n48m-novbarg285`.

**Türkçe:** **League of Legends doğru çiziliyor** (Metal 285): oyun, Metal'in yansıma (reflection) yanıtında olmayan köşe girdilerini kapatıyordu; artık `vertexBuffer.N` girdileri Apple sürücüsündeki gibi listeleniyor. Kapatmak: `/private/tmp/n48m-novbarg285`.

## 0.1.0-rc7l (2026-12-06)

**Safari uses the card with `authenticated-root` ON**: drawing and H.264 / HEVC decoding work on a sealed system (no Recovery step, no snapshot). Only AV1 / VP9 in Safari still need it disabled. On / off: RDNA4 Settings or RDNA4 Control.

**Türkçe:** Safari `authenticated-root` açıkken de ekran kartında çizer ve H.264 / HEVC'yi kartta çözer (mühürlü sistem, Kurtarma adımı yok). Aç / kapat: RDNA4 Settings ya da RDNA4 Control.

## 0.1.0-rc6b (2026-12-02)

the app allow-list holds **1024** apps (was 128) and is filled by priority (GPU helpers and browsers first, not alphabetically); your allow / exclude lists survive Uninstall -> Install; the installer sets OpenCore `ResizeAppleGpuBars` to `10` (with `0` the card gets a 256 MiB BAR and AV1 / VP9 video falls back to software).

**Türkçe:** uygulama izin listesi 128 yerine **1024** uygulama alır ve önceliğe göre dolar; allow / exclude listeleri kaldır/kur sırasında korunur; kurulum OpenCore'da `ResizeAppleGpuBars = 10` yapar (0 olunca AV1 / VP9 video yazılıma düşüyordu).

## 0.1.0-rc6a (2026-12-02)

hardware **AV1** decoding, and **Safari on the card** (drawing + AV1 / VP9 / YouTube live / H.264 / HEVC): Safari's load on YouTube drops from about 100 % of a core to 2-4 %. AV1 / VP9 need `authenticated-root` disabled (since rc7l the rest does not), see [AV1 hardware decoding](docs/SETTINGS.md#av1-hardware-decoding-youtube-safari-edge). It installs on an **RX 9070 / RX 9070 XT** (proven on the developer's machine) and on an **RX 9060 XT** (experimental: desktop, Metal and two monitors work on a tester's card; open issues below). Read `READ FIRST.txt` in the DMG before you install, and

**Türkçe:** donanım **AV1** çözme ve **Safari ekran kartında** (çizim + AV1 / VP9 / YouTube canlı yayın / H.264 / HEVC); YouTube'da Safari'nin yükü ~%100'den %2-4'e iner. AV1 / VP9 için `authenticated-root` kapalı olmalı (aşağıda AV1 bölümü).
