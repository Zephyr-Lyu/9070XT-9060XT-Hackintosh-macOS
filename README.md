> ### Support
> **If this project helps you, a small donation would mean a lot: I'd like to buy a plane ticket to spend New Year's with my family. Thank you! 🙂**
>
> **PayPal:** [☕ $5](https://paypal.me/EdenEko/5USD) · [$10](https://paypal.me/EdenEko/10USD) · [$15](https://paypal.me/EdenEko/15USD) · [$20](https://paypal.me/EdenEko/20USD) · [any amount](https://paypal.me/EdenEko)
>
> **USDT (TRC20 / Tron): `TNgv4mS487ehi96rg5TF5Lgij9fbtASXMM`**
>
> **Send USDT on the TRC20 (Tron) network only; funds sent on another network can be lost.**

> **Download:** the installer DMG is on the [Releases](../../releases/latest) page (`RDNA4-macOS-0.1.2.dmg`).
> **macOS 27.2 (Golden Gate, NullMoth Liberator):** the same 0.1.2 driver for the RX 9070 / 9070 XT on macOS 27 is in its own repo:
> [9070XT-Hackintosh-macOS27](https://github.com/ekremx25/9070XT-Hackintosh-macOS27) (one-click installer run from macOS 26; Liberator updates need no manual steps).
> **New in 0.1.2:** **HDR off really returns the monitor to SDR** (the driver tells the monitor "SDR" for 2 seconds before the HDR
> packet stops; some monitors stayed in their HDR look with odd contrast), a **third display** on the RX 9070 / 9070 XT (main +
> second monitor on DisplayPort + a monitor on HDMI; first stage: HDMI at 1920 x 1080 60 Hz, the main display stays at 60 Hz with
> three displays; old behaviour: `sudo nvram navi48-nohdmi3=1`) and **rotation for the second display**.
> Kernel 0.1.158, Navi48Accel 0.0.25. Already on 0.1.1 / 0.1.0: RDNA4 Install -> Update, restart once.
> **New in 0.1.1:** **HDR on every DisplayPort monitor that offers it**, not only on the reference 4K monitor: the **second display**
> gets its own High Dynamic Range switch (checked on an RX 9070 XT with a DisplayHDR 400 monitor), and **any main monitor** on
> DisplayPort gets HDR10 modes on its own rate list.
> The monitor's EDID must announce HDR10; HDMI monitors: not yet. Kernel 0.1.154, RDNA4FB 0.0.60, Navi48Accel 0.0.24.
> Already on 0.1.0: RDNA4 Install -> Update, restart once.
> **New in 0.1.0** (the first release without "rc"): **YouTube / browser AV1 video that stuttered or dropped to 480p** is fixed (plug-in 0.2.2 decodes AV1 "intra
> block copy" pictures instead of refusing them). **The card's real name in Metal** (an RX 9060 XT no longer shows as "RX 9070 XT",
> Metal 286). The aerial wallpaper / screen saver gets the card. **RX 9060 XT sleep problems fixed:** real sleep and wake work
> on an RX 9060 XT (tester: three sleeps in a row in one boot, each wake ~3.5 s; kernel 0.1.152 / 0.1.153). Off by default; turn it on with
> `sudo nvram navi48-s3=2 navi48-s3foreign=1` and restart (`navi48-s3=1` = one boot only). Also an opt-in for an
> RX 9070 / 9070 XT whose main monitor is not the reference 4K one (`sudo nvram navi48-s3foreign=1`). Details: READ FIRST on the DMG.
> **New in rc7n:** **Variable refresh rate (VRR / Adaptive-Sync / FreeSync)** on every DisplayPort monitor that offers it, main and
> second display, detected from the monitor itself: turn Adaptive-Sync on in the monitor's menu, then System Settings > Displays >
> Refresh Rate > "Variable (48-160 Hertz)". **WindowServer first:** the desktop's GPU work has the top queue priority, so a busy
> game keeps it waiting less (worst wait 104 -> 40 ms). Kernel 0.1.151, RDNA4FB 0.0.59, Navi48Accel 0.0.23. HDMI VRR: not yet.
> **New in rc7m:** **League of Legends draws correctly** (Metal 285): pipeline reflection now lists the vertex-descriptor
> buffers (`vertexBuffer.N`) as Apple's driver does, so the game no longer switches its vertex inputs off. Off: `/private/tmp/n48m-novbarg285`.
> **New in rc7l:** **Safari uses the card with `authenticated-root` ON**: drawing and H.264 / HEVC decoding work on a sealed
> system (no Recovery step, no snapshot). Only AV1 / VP9 in Safari still need it disabled. On / off: RDNA4 Settings or RDNA4 Control.
> **HDR, 10-bit desktop, colours, rotation, fans, switches:** how to turn them on and tune them is in [Settings guide](#settings-guide-what-you-can-change).
> **New in rc6b:** the app allow-list holds **1024** apps (was 128) and is filled by priority (GPU helpers and browsers first, not
> alphabetically); your allow / exclude lists survive Uninstall -> Install; the installer sets OpenCore `ResizeAppleGpuBars` to `10`
> (with `0` the card gets a 256 MiB BAR and AV1 / VP9 video falls back to software).
> **Since rc6a:** hardware **AV1** decoding, and **Safari on the card** (drawing + AV1 / VP9 / YouTube live / H.264 / HEVC): Safari's
> load on YouTube drops from about 100 % of a core to 2-4 %. AV1 / VP9 need `authenticated-root` disabled (since rc7l the rest
> does not), see [AV1 hardware decoding](#av1-hardware-decoding-youtube-safari-edge).
> It installs on an **RX 9070 / RX 9070 XT** (proven on the developer's machine) and on an **RX 9060 XT** (experimental: desktop,
> Metal and two monitors work on a tester's card; open issues below). Read `READ FIRST.txt` in the DMG before you install, and
> **back up your EFI folder to a USB stick first**: the installer edits your OpenCore `config.plist` (it keeps a backup and adds a
> boot-menu entry that restores it).
>
> **Türkçe:** RX 9070 / 9070 XT ve RX 9060 XT için macOS (Hackintosh) sürücüsü. Kurulum DMG'si [Releases](../../releases/latest)
> sayfasında. Kurmadan önce EFI klasörünüzü bir USB belleğe yedekleyin ve DMG'deki `READ FIRST.txt` dosyasını okuyun.
> **macOS 27.2 (Golden Gate):** RX 9070 / 9070 XT için aynı 0.1.2 sürücüsü ayrı depoda: [9070XT-Hackintosh-macOS27](https://github.com/ekremx25/9070XT-Hackintosh-macOS27).
> RX 9070 XT'de kanıtlandı; RX 9060 XT deneysel (masaüstü, Metal ve iki monitör çalışıyor). Kendi sorumluluğunuzdadır.
> **rc6b'de yeni:** uygulama izin listesi 128 yerine **1024** uygulama alır ve önceliğe göre dolar; allow / exclude listeleri
> kaldır/kur sırasında korunur; kurulum OpenCore'da `ResizeAppleGpuBars = 10` yapar (0 olunca AV1 / VP9 video yazılıma düşüyordu).
> **rc6a'dan beri:** donanım **AV1** çözme ve **Safari ekran kartında** (çizim + AV1 / VP9 / YouTube canlı yayın / H.264 / HEVC);
> YouTube'da Safari'nin yükü ~%100'den %2-4'e iner. AV1 / VP9 için `authenticated-root` kapalı olmalı (aşağıda AV1 bölümü).
> **0.1.2'de yeni:** **HDR kapatılınca monitör gerçekten SDR'ye döner** (sürücü, HDR paketi durmadan önce 2 saniye boyunca monitöre
> "SDR" bildirir; bazı monitörler tuhaf kontrastla HDR görünümünde kalıyordu), RX 9070 / 9070 XT'de **üçüncü ekran** (DisplayPort'ta
> ana + ikinci monitör + HDMI'da bir monitör; ilk aşama: HDMI 1920 x 1080 60 Hz, üç ekranda ana ekran 60 Hz'de kalır; eski davranış:
> `sudo nvram navi48-nohdmi3=1`) ve **ikinci ekranda döndürme**.
> Çekirdek 0.1.158, Navi48Accel 0.0.25. 0.1.1 / 0.1.0 kuruluysa: RDNA4 Install -> Update, bir kez yeniden başlatın.
> **0.1.1'de yeni:** **HDR'yi sunan her DisplayPort monitörde HDR**, yalnızca referans 4K monitörde değil: **ikinci ekran** kendi
> Yüksek Dinamik Aralık anahtarını alır (RX 9070 XT'de DisplayHDR 400 bir monitörle denendi), DisplayPort'taki **her ana monitör**
> kendi hız listesinde HDR10 kiplerini alır.
> Monitörün EDID'i HDR10 bildirmeli; HDMI monitörler: henüz yok. Çekirdek 0.1.154, RDNA4FB 0.0.60, Navi48Accel 0.0.24.
> 0.1.0 kuruluysa: RDNA4 Install -> Update, bir kez yeniden başlatın.
> **0.1.0'da yeni** ("rc" olmayan ilk sürüm): **YouTube / tarayıcıda takılan ya da 480p'ye düşen AV1 video** düzeldi (eklenti 0.2.2, AV1 "intra block copy"
> karelerini reddetmek yerine kartta çözer). **Metal'de kartın gerçek adı** (RX 9060 XT artık "RX 9070 XT" görünmez, Metal 286).
> Hareketli duvar kâğıdı / ekran koruyucu kartı kullanır. **RX 9060 XT uyku sorunları giderildi:** RX 9060 XT gerçek uykuya girip
> uyanıyor (test: aynı açılışta art arda 3 uyku, her uyanış ~3,5 sn; çekirdek 0.1.152 / 0.1.153). Varsayılan kapalı; açmak için
> `sudo nvram navi48-s3=2 navi48-s3foreign=1` yazıp yeniden başlatın (`navi48-s3=1` = yalnızca bir açılış). Ayrıca ana monitörü referans
> 4K olmayan RX 9070 / 9070 XT için isteğe bağlı anahtar (`sudo nvram navi48-s3foreign=1`). Ayrıntı: DMG'deki READ FIRST.
> **rc7n'de yeni:** **Değişken yenileme hızı (VRR / Adaptive-Sync / FreeSync)**: destekleyen her DisplayPort monitörde, ana ve ikinci
> ekranda, monitörden kendisi algılanır: monitörün menüsünde Adaptive-Sync'i açın, sonra Sistem Ayarları > Ekranlar > Yenileme hızı >
> "Değişken (48-160 Hertz)". **Önce WindowServer:** masaüstünün GPU işi en yüksek kuyruk önceliğinde, ağır bir oyun onu daha az
> bekletir (en kötü bekleme 104 -> 40 ms). HDMI'da VRR henüz yok.
> **rc7m'de yeni:** **League of Legends doğru çiziliyor** (Metal 285): oyun, Metal'in yansıma (reflection) yanıtında olmayan köşe
> girdilerini kapatıyordu; artık `vertexBuffer.N` girdileri Apple sürücüsündeki gibi listeleniyor. Kapatmak: `/private/tmp/n48m-novbarg285`.
> **rc7l'de yeni:** Safari `authenticated-root` açıkken de ekran kartında çizer ve H.264 / HEVC'yi kartta çözer (mühürlü sistem,
> Kurtarma adımı yok). Aç / kapat: RDNA4 Settings ya da RDNA4 Control.
> **HDR, 10 bit masaüstü, renkler, döndürme, fanlar, anahtarlar:** nasıl açılıp ayarlandığı [Settings guide](#settings-guide-what-you-can-change) bölümünde (Türkçesi ve Çincesi de var).
> **中文：** HDR、10 位桌面、色彩、旋转、风扇及各开关的设置方法见 [Settings guide](#settings-guide-what-you-can-change)（含中文）。

![League of Legends on an RX 9070 XT under macOS Tahoe 26.7.3 (4K, 196 FPS)](docs/images/lol-rx9070xt.jpg)
*League of Legends on an RX 9070 XT, macOS Tahoe 26.7.3, 4K: 196 FPS (rc7m, Metal 285).*

### Special thanks / 特别感谢
- **Roigo**: thank you for testing and for your help.
- 特别感谢 **moka6483** 的测试与帮助。

## Good to know before you start

**1. The first boot after installing: wait about 3 minutes before you open apps.**
The driver gives the GPU only to applications on its allow-list. On the very first boot after the install that list reaches the driver
about 2-3 minutes after the desktop appears. An app opened before that (a login item, or an app macOS reopens by itself, such as
Premiere Pro, Steam or a browser) starts **without the GPU**: white or empty windows, a "GPU not supported" warning, or the app closes.
**Fix: quit it (Cmd+Q) and open it again.** From the second boot on, the apps already installed get the GPU from the first second, and
an app you install later is added within about 30 seconds. The same one-time wait happens once after a boot that did not finish
cleanly (power cut, forced restart).

**2. YouTube in AV1 on the card (Edge / Chrome / Brave / Opera).**
Since rc6a the card decodes **AV1** in hardware (with `authenticated-root` disabled, see
[AV1 hardware decoding](#av1-hardware-decoding-youtube-safari-edge)); **H.264, HEVC and VP9** are decoded on the card either way.
- **Safari:** nothing to do. It plays YouTube's AV1 (and VP9, live streams included) on the card by itself.
- **Edge, Chrome, Brave, Opera:** these browsers get VP9 from YouTube (also on the card). To have YouTube send them **AV1**, add our
  small user script:
  1. install the **Tampermonkey** extension: [Edge Add-ons](https://microsoftedge.microsoft.com/addons/detail/tampermonkey/iikmkjmpaadaobahmlepeloendndfphd) / [Chrome Web Store](https://chromewebstore.google.com/detail/tampermonkey/dhdgffkkebhmkfjojejmpbldmpobfkfo) (Brave and Opera use the Chrome one);
  2. open the browser's extension page (`edge://extensions` / `chrome://extensions`) -> Tampermonkey -> **Details** -> turn on
     **Allow user scripts**;
  3. open **[youtube-prefer-av1.user.js](https://raw.githubusercontent.com/ekremx25/9070XT-9060XT-Hackintosh-macOS/main/tools/youtube-av1/youtube-prefer-av1.user.js)** and click **Install** in Tampermonkey (RDNA4 Control 1.2.1 -> **Video** has a
     button for this).
- **Firefox:** decodes AV1 on the CPU; set `media.av1.enabled` to `false` in `about:config` so YouTube sends it VP9.

Reload the YouTube tab afterwards. "Stats for nerds" (right-click the video) shows `av01` (Safari, and Chromium browsers with the
script) or `vp09`. YouTube live streams have no AV1 version, they always come as VP9 (on the card too).

**3. Sleep (RX 9070 / 9070 XT): wake with the POWER BUTTON.** Apple menu > Sleep really puts the Mac to sleep, as often as you
like (rc5c). **Press the power button once (short) to wake it; mouse and keyboard do not wake it.** Both monitors and 160 Hz
come back after about 10 seconds. If a wake ever ends with black screens, hold the power button to restart: that one next boot
keeps the Mac awake, the boot after it sleeps again. Only one real sleep per boot: `sudo nvram navi48-s3one=1`. Turn sleep off
with `sudo nvram navi48-s3=0` (restart), back on with `sudo nvram navi48-s3=2`. RX 9060 XT: sleep works since 0.1.0 (off by default; on: `sudo nvram navi48-s3=2 navi48-s3foreign=1`, restart).
**Real sleep needs the monitor it was written for** (the 3840 x 2160 reference monitor as the main display). With any other main
monitor the driver cannot light the display again after a sleep, so from rc6z on it does not let the Mac sleep there: Apple menu >
Sleep turns the displays off, the Mac stays awake, a key or the mouse brings the picture back (before rc6z: black screen after the
wake). From 0.1.0 `sudo nvram navi48-s3foreign=1` allows real sleep there too (DisplayPort main monitor, HBR2 x 4).

### Türkçe: Başlamadan önce bilinmesi gerekenler

**1. Kurulumdan sonraki ilk açılışta uygulamaları açmadan önce yaklaşık 3 dakika bekleyin.** Sürücü GPU'yu yalnızca izin listesindeki
uygulamalara verir. Kurulumdan sonraki ilk açılışta bu liste, masaüstü geldikten 2-3 dakika sonra sürücüye ulaşır. Bundan önce açılan
bir uygulama (oturumla açılanlar ya da macOS'un kendiliğinden yeniden açtığı Premiere Pro, Steam, tarayıcı gibi) **GPU'suz** başlar:
beyaz/boş pencere, "GPU desteklenmiyor" uyarısı ya da kapanma. **Çözüm: uygulamayı kapatıp (Cmd+Q) yeniden açın.** İkinci açılıştan
itibaren kurulu uygulamalar ilk saniyeden GPU alır; sonradan kurduğunuz bir uygulama da yaklaşık 30 saniye içinde listeye eklenir.
Düzgün kapanmayan bir açılıştan sonra (elektrik kesintisi, zorla yeniden başlatma) bu bekleme bir kez daha olur.

**2. YouTube'da AV1, ekran kartında (Edge / Chrome / Brave / Opera).** rc6a'dan beri kart **AV1**'i donanımda çözer
(`authenticated-root` kapalıyken, bkz. [AV1 hardware decoding](#av1-hardware-decoding-youtube-safari-edge)); **H.264, HEVC ve VP9**
her durumda kartta çözülür.
- **Safari:** hiçbir şey gerekmez; YouTube'un AV1'ini (ve canlı yayınlar dahil VP9'u) kendiliğinden kartta oynatır.
- **Edge, Chrome, Brave, Opera:** bu tarayıcılara YouTube VP9 gönderir (o da kartta çözülür). **AV1** göndermesi için küçük
  kullanıcı betiğimizi ekleyin:
  1. **Tampermonkey** eklentisini kurun: [Edge Eklentileri](https://microsoftedge.microsoft.com/addons/detail/tampermonkey/iikmkjmpaadaobahmlepeloendndfphd) / [Chrome Web Mağazası](https://chromewebstore.google.com/detail/tampermonkey/dhdgffkkebhmkfjojejmpbldmpobfkfo) (Brave ve Opera Chrome'dakini kullanır);
  2. tarayıcının eklenti sayfasında (`edge://extensions` / `chrome://extensions`) -> Tampermonkey -> **Ayrıntılar** ->
     **"Kullanıcı betiklerine izin ver"** (Allow user scripts) anahtarını açın;
  3. **[youtube-prefer-av1.user.js](https://raw.githubusercontent.com/ekremx25/9070XT-9060XT-Hackintosh-macOS/main/tools/youtube-av1/youtube-prefer-av1.user.js)** bağlantısını açıp Tampermonkey'de **Yükle**'ye basın (RDNA4 Control 1.2.1 -> **Video**
     sekmesindeki düğme de açar).
- **Firefox:** AV1'i işlemcide çözer; `about:config` sayfasında `media.av1.enabled` değerini `false` yapın, YouTube VP9 göndersin.

Ardından YouTube sekmesini yenileyin. Videoya sağ tıklayıp "İstatistikler"de `av01` (Safari'de ve betikli Chromium tarayıcılarda) ya
da `vp09` görürsünüz. YouTube canlı yayınlarının AV1 sürümü yoktur, her zaman VP9 gelir (o da kartta).

**3. Uyku (RX 9070 / 9070 XT): GÜÇ TUŞUYLA uyandırın.** Apple menüsü > Uyut Mac'i gerçekten uyutur, istediğiniz kadar (rc5c).
**Uyandırmak için güç tuşuna bir kez kısa basın; fare ve klavye uyandırmaz.** İki monitör ve 160 Hz yaklaşık 10 saniyede geri gelir.
Bir uyanma kara ekranla biterse güç tuşuna basılı tutup yeniden başlatın: sonraki tek açılış Mac'i uyutmaz, ondan sonraki yine
uyutur. Açılış başına tek gerçek uyku: `sudo nvram navi48-s3one=1`. Uykuyu kapatmak: `sudo nvram navi48-s3=0` (yeniden başlatın),
açmak: `sudo nvram navi48-s3=2`. RX 9060 XT: uyku 0.1.0'dan beri çalışıyor (varsayılan kapalı; açmak: `sudo nvram navi48-s3=2 navi48-s3foreign=1`, yeniden başlatın).
**Gerçek uyku, yazıldığı monitörü ister** (ana ekran olarak 3840 x 2160 başvuru monitörü). Başka bir ana monitörde sürücü uykudan
sonra ekranı yeniden yakamıyor; bu yüzden rc6z'den itibaren orada Mac'i uyutmuyor: Elma menüsü > Uyku ekranları kapatır, Mac uyanık
kalır, bir tuş ya da fare görüntüyü geri getirir (rc6z'den önce: uyanınca kara ekran). 0.1.0'dan beri `sudo nvram navi48-s3foreign=1` orada da gerçek uykuya izin verir (DisplayPort ana monitör, HBR2 x 4).

# RDNA4 driver for macOS (AMD Radeon RX 9070 / 9070 XT / RX 9060 XT)

An open driver stack that runs the macOS 26 (Tahoe) desktop on an AMD RDNA4 graphics card in an OpenCore PC:
kernel driver, display, Metal, video decode and encode, with a one-click installer.

## What works (proven on an RX 9070 XT, macOS 26.7.2)

| Area | State |
|---|---|
| Desktop | WindowServer on the card (Metal), AMFI and SIP left on (each Mac signs its own Metal bundle) |
| Displays | DisplayPort 4K at 160 Hz + a second monitor at 165 Hz; modes and rates from the monitor's EDID; HDMI 2.0 up to 165 Hz |
| Hot-plug | second monitor plugged / unplugged / moved while running, also while a video plays |
| Metal | Metal 3 for apps (Metal 4 layer for applications), OpenGL through Apple's GL-on-Metal renderer |
| WebGL | Google Maps (vector map) in Edge: 3D textures and their mipmaps, MSAA, integer vertex attributes (Navi48Metal 231-234) |
| Scaled HiDPI | 4K in a scaled mode (e.g. 3008x1692): only finished frames reach the screen (glass sidebars no longer flicker; Navi48Metal 235) |
| Video decode | H.264, HEVC (Main / Main10), VP9 on the card's VCN; Edge, Brave, Firefox, VLC, QuickTime. AV1 (8/10-bit, up to 4096x2304) in Safari and Edge; Safari also VP9 (YouTube live) and H.264 / HEVC on the card, see [AV1 hardware decoding](#av1-hardware-decoding-youtube-safari-edge) |
| Video encode | H.264 and HEVC hardware encoders through VideoToolbox (OBS, ffmpeg `*_videotoolbox`) |
| Fans | the card's own curve by default; Quiet / Cool presets and "fans always on" in RDNA4 Settings; a custom five-point curve (NVRAM `navi48-fan-curve`) verified on the card |
| Temperatures | hot spot and fan in the accelerator's statistics (always); edge / memory / power from the driver's reading when the video engine is idle; SMC keys for iStat Menus through `tools/smcnavi48gpu` |
| RX 9060 XT (Navi 44) | identified by the same kext; bring-up runs in test steps (PSP, engines) on testers' cards; no acceleration yet |

Known issues: see [Known issues](#known-issues).

## Install (users)

Download the DMG from **Releases**, open it, open **RDNA4 Install** and follow
[installer/README-INSTALL.md](installer/README-INSTALL.md). In short: back up your EFI folder to a USB stick, open the app
(first time: right-click -> Open), read the list of changes, click **Install**, type your password into macOS's own dialog,
click **Allow** once in Privacy & Security, restart. Settings, report and uninstall: Applications -> RDNA4.

The installer edits your OpenCore `config.plist` (backed up first), adds the kexts and boot-args, creates a signing key that
never leaves your Mac, and adds an OpenCore boot-menu entry that puts your old settings back.

**Manual install (no installer).** Prefer to do it yourself? Every step the installer takes is written out in
[installer/README-INSTALL.md -> Manual install](installer/README-INSTALL.md#manual-install-for-experts): which kexts go into
`EFI/OC/Kexts` and in which `Kernel -> Add` order, which boot-args, the SIP setting, which files go into `/Library` and
`/usr/local/navi48`, the NVRAM switches, and how to undo it all. The installer is only a convenience; it does not build or replace
your EFI.

> **Türkçe:** Kurulum programını kullanmak istemiyorsanız her adım elle nasıl yapılır,
> [installer/README-INSTALL.md -> Manual install](installer/README-INSTALL.md#manual-install-for-experts) bölümünde yazıyor
> (EFI'ye hangi kext'ler, `config.plist`'e hangi girdiler, `/Library`'ye hangi dosyalar, nasıl geri alınır).

### Busy boost: speed or a cooler card (your choice)

The installer turns **busy boost** ON. While any application keeps the GPU busy (at least 12 ms in every 100 ms), the card does
not drop into its rest state and the graphics clock stays at the top. Choose what you prefer:

| | Busy boost ON (default) | Busy boost OFF |
|---|---|---|
| Geekbench Metal / game FPS | highest | a little lower in heavy games |
| Browser video, window drawing (RX 9070 XT, 4K 160 Hz) | ~120-135 W, ~3300 MHz, hot spot 64-68 C | ~55 W, hot spot ~50-57 C, fan at its minimum |
| Truly idle desktop | ~50-60 W | ~50-60 W (the same) |

Switch it in **RDNA4 Control** (Performance -> Busy boost, version 1.1 or newer) or in Terminal, then restart:

```bash
sudo nvram navi48-boost=0   # OFF: cooler and quieter
sudo nvram navi48-boost=2   # ON: highest performance (installer default)
```

Use `0` to turn it off, not `nvram -d`: on some machines a deleted key comes back after a restart.

> **Türkçe:** Kurulum "busy boost"u **açık** bırakır: bir uygulama kartı kullandığı sürece saat en yüksekte kalır. En yüksek puan ve
> FPS'i verir, ama tarayıcıda video izlerken bile kart ~120-135 W çeker ve ısınır. Kapalıyken aynı işlerde ~55 W ve ~50-57 °C,
> fan sessiz; ağır oyunlarda FPS biraz düşebilir. RDNA4 Control'dan (Performans -> Busy boost) ya da yukarıdaki komutla
> değiştirip yeniden başlatın: `0` = kapalı, `2` = açık.

## Settings guide: what you can change

Everything here is optional; the driver works without touching any of it. Commands go into **Terminal** (Applications -> Utilities).

### Display: HDR, 10-bit, colours, rotation (RX 9070 / 9070 XT)

HDR works on **every DisplayPort monitor** that reports HDR10 (HDR static metadata with ST 2084) in its EDID: the main display
(reference 4K monitor since rc7k; any other monitor since 0.1.1) and, since 0.1.1, the **second display**
(checked with a DisplayHDR 400 monitor). It is on by default: nothing to install. HDMI monitors: no HDR yet. Some monitors need
HDR allowed in their own menu (OSD).

| What | How |
|---|---|
| **Turn HDR on / off** | System Settings -> Displays -> choose the monitor -> **High Dynamic Range**. Works while a video plays too. |
| **HDR colours stronger** (optional) | `mkdir -p /Users/Shared/RDNA4 && echo "110 108" > /Users/Shared/RDNA4/hdr-vivid`. The two numbers are **saturation** and **brightness** in percent (saturation 50-200, brightness 70-200; `100 100` = exactly as macOS draws it). Takes effect within 2 seconds, no restart. Back to normal: `rm /Users/Shared/RDNA4/hdr-vivid`. |
| **10-bit desktop** (SDR, smoother gradients) | Run `Tools/depth 30` from the DMG once (drag `depth` from the DMG's `Tools` folder into Terminal, type ` 30`, press Enter). `depth` alone lists the modes, `depth 24` goes back to 8-bit. macOS keeps the choice after a restart. |
| **Rotate the screen** 90 / 180 / 270 | System Settings -> Displays -> choose the monitor -> **Rotation**. Main display, and since 0.1.2 the second display (off for the second display: `sudo nvram navi48-rotate2=0`, then restart). |
| **Third display on HDMI** (0.1.2; RX 9070 / 9070 XT) | With a main and a second monitor on DisplayPort, a monitor on HDMI is lit as a third display (1920 x 1080, 60 Hz; the main display stays at 60 Hz with three displays). Old behaviour (HDMI dark, main display at its full rate): `sudo nvram navi48-nohdmi3=1`, then restart. Undo: `sudo nvram -d navi48-nohdmi3`. |
| **Login screen** | comes up in 10-bit / HDR about 6 seconds after the login window appears. |
| **10-bit off completely** | `sudo nvram rdna4-10bit=0`, then restart. |
| **HDR off completely** (the driver offers no HDR) | `sudo nvram rdna4-hdr=0`, then restart. Undo: `sudo nvram -d rdna4-hdr`. |
| **HDR on the second display** (0.1.1) | Same switch, per display. Its HDR picture is sent as 8 bit; after a refresh-rate change HDR comes back about 5 seconds later. Off for the second display only: `sudo nvram navi48-hdr2=0`, then restart. Undo: `sudo nvram -d navi48-hdr2`. |

**Tip:** a 4K monitor at "looks like 3008 x 1692" makes the desktop far heavier at 160 Hz (WindowServer draws 6016 x 3384 frames,
more than a 160 Hz frame has time for). If the desktop or HDR stutters, choose the default 4K size in System Settings -> Displays.

### Safari, fans, clocks

| What | How |
|---|---|
| **Safari on the card** (on by default since rc7l) | RDNA4 Settings -> "Safari on the card", or RDNA4 Control -> Video. Quit Safari and open it again. |
| **Fans** (Automatic / Quiet / Cool / always on) | RDNA4 Settings (in Applications -> RDNA4). Your own curve: **RDNA4 Control** (separate DMG on the Releases page) -> Fans. Takes effect after a restart. |
| **Busy boost, GPU clock floor** | RDNA4 Control, see [Busy boost](#busy-boost-speed-or-a-cooler-card-your-choice). |

### If something goes wrong: switches back to the older behaviour

Each new fix has a switch that turns it off, so you can tell whether it is the cause. Send **RDNA4 Report** (zip) either way.

- **boot-arg** switches: open `EFI/OC/config.plist` (mount the EFI partition first), go to NVRAM -> Add ->
  `7C436110-AB2A-4BBB-A880-FE41995C9F82` -> `boot-args`, add the word at the end with a space before it, save, restart.
  Remove the word again to undo.
- **file** switches (`/private/tmp/...`): `touch /private/tmp/<name>`, then quit and reopen the app. They are gone after a restart.

| Problem since | Switch (turns the fix off) |
|---|---|
| HDR off / on while a video plays (rc7k) | boot-args `navi48-hdryield=0` and / or `navi48-hdrpkt=0` |
| Login screen in 10-bit / HDR (rc7k) | boot-arg `navi48-loginfast=0` |
| Photoshop 4K picture freeze after a pointer update (rc7k) | boot-arg `navi48-curgrace=0` |
| Text moved on the Photoshop canvas (rc7k, Metal 280) | file `/private/tmp/n48m-nowr280` |
| HDR colour strength (rc7k) | file `/private/tmp/n48m-nohdrvivid278` (or remove `/Users/Shared/RDNA4/hdr-vivid`) |

**A short pink flash is normal.** In a newly opened app (more often with HDR on) a window or part of it can be pink for a moment.
The first time a shader is needed, it is translated for the card and drawn pink until then; the result is saved in
`/private/var/tmp/n48m-spv`, so the same app / view is never pink again. It is not a fault and needs no action.

> **Türkçe - Ayarlar rehberi:** hepsi isteğe bağlı; sürücü bunlara dokunmadan da çalışır. Komutlar **Terminal**'e yazılır.
> - **HDR aç / kapat** (RX 9070 / 9070 XT; HDR10 bildiren her DisplayPort monitör: ana ekran ve 0.1.1'den beri ikinci ekran; HDMI'da henüz yok; varsayılan açık):
>   Sistem Ayarları -> Ekranlar -> monitörü seçin -> **Yüksek Dinamik Aralık**. Video oynarken de çalışır.
> - **İkinci ekranda HDR** (0.1.1): aynı anahtar, ekran başına. Görüntü 8 bit gönderilir; yenileme hızı değişince HDR ~5 sn sonra geri gelir.
>   Yalnızca ikinci ekran için kapatmak: `sudo nvram navi48-hdr2=0`, yeniden başlatın (geri almak: `sudo nvram -d navi48-hdr2`).
> - **HDR renkleri daha canlı:** `mkdir -p /Users/Shared/RDNA4 && echo "110 108" > /Users/Shared/RDNA4/hdr-vivid`. İlk sayı
>   **doygunluk**, ikincisi **parlaklık** (yüzde; doygunluk 50-200, parlaklık 70-200; `100 100` = macOS'un çizdiği gibi).
>   2 saniyede etkili olur, yeniden başlatma gerekmez. Normale dönmek: `rm /Users/Shared/RDNA4/hdr-vivid`.
> - **10 bit masaüstü:** DMG'deki `Tools` klasöründen `depth`'i Terminal'e sürükleyin, ` 30` yazıp Enter'a basın (bir kez yeter).
>   `depth` modları listeler, `depth 24` 8 bite döner. Seçim yeniden başlatmadan sonra da kalır.
> - **Ekranı döndürmek** 90 / 180 / 270: Sistem Ayarları -> Ekranlar -> monitör -> **Döndürme**. Ana ekran ve 0.1.2'den beri ikinci ekran (ikinci ekran için kapatmak: `sudo nvram navi48-rotate2=0`, yeniden başlatın).
> - **HDMI'da üçüncü ekran** (0.1.2; RX 9070 / 9070 XT): DisplayPort'ta ana + ikinci monitör varken HDMI'daki monitör üçüncü ekran olarak açılır (1920 x 1080, 60 Hz; üç ekranda ana ekran 60 Hz'de kalır). Eski davranış (HDMI karanlık, ana ekran tam hızında): `sudo nvram navi48-nohdmi3=1`, yeniden başlatın.
> - **Giriş ekranı** giriş penceresinden ~6 sn sonra 10 bit / HDR olur.
> - **10 biti tamamen kapatmak:** `sudo nvram rdna4-10bit=0`; **HDR'yi tamamen kapatmak:** `sudo nvram rdna4-hdr=0` (geri almak:
>   `sudo nvram -d rdna4-hdr`); ikisinden sonra yeniden başlatın.
> - **İpucu:** 4K monitör "3008 x 1692 gibi görünür" ayarında masaüstü 160 Hz'de çok ağırlaşır; takılma olursa Ekranlar'dan
>   varsayılan 4K boyutunu seçin.
> - **Safari ekran kartında** (rc7l'den beri varsayılan açık): RDNA4 Settings -> "Safari on the card" ya da RDNA4 Control -> Video.
> - **Fanlar:** RDNA4 Settings (Uygulamalar -> RDNA4); kendi eğriniz için **RDNA4 Control** -> Fans; yeniden başlatınca etkili olur.
> - **Sorun olursa** yeni düzeltmeleri kapatan anahtarlar (yukarıdaki tablo): boot-arg olanlar `EFI/OC/config.plist` -> NVRAM -> Add ->
>   `7C436110-AB2A-4BBB-A880-FE41995C9F82` -> `boot-args` satırının sonuna boşlukla eklenir, kaydedilip yeniden başlatılır; dosya
>   olanlar `touch /private/tmp/<ad>` ile açılır, uygulama yeniden açılınca etkili olur, yeniden başlatınca kendiliğinden gider.
>   Her durumda **RDNA4 Report** (zip) gönderin.
>
> **Kısa bir pembe ekran normaldir.** Yeni açılan bir uygulamada (HDR açıkken daha sık) pencere ya da bir kısmı bir an pembe
> olabilir. Bir shader ilk kez gerektiğinde kart için çevrilir, o sırada pembe çizilir; sonuç `/private/var/tmp/n48m-spv` içine
> kaydedilir, aynı uygulama / görünüm bir daha pembe olmaz. Hata değildir, bir şey yapmanız gerekmez.

> **中文 - 设置指南：** 以下全部可选；不做任何更改驱动也能正常工作。命令在 **终端**（应用程序 -> 实用工具）中输入。
> - **开 / 关 HDR**（RX 9070 / 9070 XT；所有声明 HDR10 的 DisplayPort 显示器：主屏，以及自 0.1.1 起的副屏；HDMI 暂不支持；默认开启）：
>   系统设置 -> 显示器 -> 选择显示器 -> **高动态范围**。播放视频时也可切换。
> - **副屏 HDR**（0.1.1）：同一个开关，每台显示器单独设置。画面以 8 位发送；更改刷新率后 HDR 约 5 秒后恢复。
>   仅关闭副屏 HDR：`sudo nvram navi48-hdr2=0`，然后重启（恢复：`sudo nvram -d navi48-hdr2`）。
> - **HDR 色彩更鲜艳：** `mkdir -p /Users/Shared/RDNA4 && echo "110 108" > /Users/Shared/RDNA4/hdr-vivid`。第一个数是
>   **饱和度**，第二个是**亮度**（百分比；饱和度 50-200，亮度 70-200；`100 100` = 与 macOS 原样一致）。2 秒内生效，无需重启。
>   恢复：`rm /Users/Shared/RDNA4/hdr-vivid`。
> - **10 位桌面：** 将 DMG 中 `Tools` 文件夹里的 `depth` 拖入终端，输入 ` 30` 后回车（只需一次）。`depth` 列出模式，
>   `depth 24` 切回 8 位。重启后仍保留。
> - **旋转屏幕** 90 / 180 / 270：系统设置 -> 显示器 -> 选择显示器 -> **旋转**。主屏，以及自 0.1.2 起的副屏（仅关闭副屏旋转：`sudo nvram navi48-rotate2=0`，然后重启）。
> - **HDMI 上的第三台显示器**（0.1.2；RX 9070 / 9070 XT）：DisplayPort 上已有主屏和副屏时，HDMI 上的显示器会作为第三台显示器点亮（1920 x 1080，60 Hz；三屏时主屏保持 60 Hz）。恢复旧行为（HDMI 不亮，主屏用满刷新率）：`sudo nvram navi48-nohdmi3=1`，然后重启。
> - **登录界面**在登录窗口出现约 6 秒后进入 10 位 / HDR。
> - **完全关闭 10 位：** `sudo nvram rdna4-10bit=0`；**完全关闭 HDR：** `sudo nvram rdna4-hdr=0`（恢复：`sudo nvram -d rdna4-hdr`）；
>   之后重启。
> - **提示：** 4K 显示器设为"看起来像 3008 x 1692"时，160 Hz 下桌面负担大得多；如有卡顿，请在显示器设置中选择默认 4K 尺寸。
> - **Safari 使用显卡**（自 rc7l 起默认开启）：RDNA4 Settings -> "Safari on the card"，或 RDNA4 Control -> Video。
> - **风扇：** RDNA4 Settings（应用程序 -> RDNA4）；自定义曲线用 **RDNA4 Control** -> Fans；重启后生效。
> - **出现问题时**可关闭新修复的开关（见上表）：boot-arg 类在 `EFI/OC/config.plist` -> NVRAM -> Add ->
>   `7C436110-AB2A-4BBB-A880-FE41995C9F82` -> `boot-args` 末尾加一个空格后添加，保存并重启；文件类用 `touch /private/tmp/<名称>`
>   开启，重新打开应用后生效，重启后自动消失。无论如何请发送 **RDNA4 Report**（zip）。
>
> **短暂显示粉色属正常现象。** 新打开的应用（开启 HDR 时更常见）中，窗口或其一部分可能短暂显示为粉色。着色器第一次被使用时
> 需要为显卡转换，转换完成前显示为粉色；结果保存在 `/private/var/tmp/n48m-spv`，同一应用 / 画面以后不会再变粉。
> 这不是故障，无需任何操作。

### AV1 hardware decoding (YouTube, Safari, Edge)

Kernel driver 0.1.91 decodes AV1 on the RX 9070 XT's video engine (VCN 5.0): 8-bit and 10-bit, film grain, up to 4096x2304.
macOS sees it through our VideoToolbox plug-in `Navi48AV1Decoder.bundle` (0.2.1) in `/System/Library/Video/Plug-Ins`, so every
app that asks VideoToolbox for AV1 gets the card. The same plug-in carries a second decoder for **VP9** (profile 0 / 2, 8- and
10-bit): Safari decodes VP9 inside its GPU process, where Apple's own VP9 path does not reach our card.

**Safari decodes AV1, VP9 (YouTube live included) and H.264 / HEVC on the card with nothing extra.** Since rc7l, drawing and
H.264 / HEVC need nothing on the system volume; AV1 and VP9 in Safari need `authenticated-root` disabled (see below).

Measured on the developers' RX 9070 XT:

| | |
|---|---|
| Correctness | AV1: 17 test streams bit-exact against dav1d; VP9: 11 streams, every picture bit-exact against FFmpeg |
| Speed | one 4K picture in 2.6 ms (AV1 8-bit) / 3.8 ms (AV1 10-bit) / 2.4 ms (VP9 8-bit) |
| YouTube in Safari (AV1) | Safari's GPU process ~100 % -> 2.6 % CPU, WindowServer 30-46 % -> 11 %, AV1 plug-in ~0.6-1.5 % |
| YouTube live in Safari (VP9) | Safari's GPU process 62-100 % -> ~4 % CPU |
| 4K60 H.264 in Safari | ~4 % CPU, decoded on the card (no software decoder in Safari's GPU process) |

**Safari's GPU path (rc7l, works with the system sealed).** Safari's GPU process loads code only from a few system folders, never
from `/Library/GPUBundles`, where Metal looks the drivers up. The drivers get a second name in
`/System/Library/CoreServices/CoreTypes.bundle/Contents/Library/RDNA4` (a macOS firmlink into the Data volume, written with the
installer's SIP setting `03000000`): hard links, the same files, no copy. `/Library/GPUBundles/Navi48Metal.bundle` and
`Navi48VADriver.bundle` link there. The installer makes it, the boot guard checks it at every start (`nb/gpubundle-links.sh`);
off: RDNA4 Settings -> "Safari on the card" or RDNA4 Control -> Video (file `/usr/local/navi48/nb/no-safari-gpu`).

**Requirement for AV1 / VP9: `authenticated-root` disabled.** The plug-in must live in `/System/Library/Video/Plug-Ins` on the
system volume (macOS loads third-party video decoders only from there), and macOS lets anything be written there only while
`authenticated-root` is disabled. The installer never changes this setting: it adds the plug-in only when it finds
`authenticated-root` already disabled (and says so in its plan otherwise). To disable it: in OpenCore add bit `0x800`
(`CSR_ALLOW_UNAUTHENTICATED_ROOT`) to `csr-active-config` (the installer's `03000000` becomes `03080000`) and restart. Without it
AV1 videos are decoded in software and Safari decodes VP9 in software; everything else works as before.

- **Safari:** nothing to do. YouTube sends Safari AV1 (or VP9) and Safari plays it on the card; H.264 / HEVC too.
- **Edge / Chrome:** VP9 is already decoded on the card there, nothing to do for it. The user script is only to make YouTube send
  these browsers **AV1** instead of VP9:
  1. install the **Tampermonkey** extension ([Edge](https://microsoftedge.microsoft.com/addons/detail/tampermonkey/iikmkjmpaadaobahmlepeloendndfphd) / [Chrome](https://chromewebstore.google.com/detail/tampermonkey/dhdgffkkebhmkfjojejmpbldmpobfkfo));
  2. open the extension page (Edge: `edge://extensions`, Chrome / Brave / Opera: `chrome://extensions`) -> Tampermonkey ->
     **Details** -> turn on **Allow user scripts**;
  3. open [youtube-prefer-av1.user.js](https://raw.githubusercontent.com/ekremx25/9070XT-9060XT-Hackintosh-macOS/main/tools/youtube-av1/youtube-prefer-av1.user.js)
     and click **Install** in Tampermonkey (RDNA4 Control 1.2 has a button for this under **Video**).
- **YouTube live streams have no AV1**: they stay VP9 in every browser (on the card, as above).
- **Check:** right-click the video -> **Stats for nerds**: the codec line shows `av01` (or `vp09`). RDNA4 Control -> Video shows
  whether hardware AV1, the plug-in, Metal for Safari and the video driver for Safari are on.
- **Limits:** at most 4096x2304; AV1 12-bit, 4:4:4 and superres streams, VP9 profile 1 / 3 (4:2:2, 4:4:4) and 12-bit go to software
  decoding.
- **Undo:** Applications -> RDNA4 -> **RDNA4 Uninstall** removes the plug-in and the Safari copies along with the rest of the driver.

Credit: the AV1 parser, the VideoToolbox plug-in structure (including the VP9 decoder's) and the user script come from
[wh0ami7/vcn-video-decoders](https://github.com/wh0ami7/vcn-video-decoders) (MIT, DrogaBox & Izzy).

> **Türkçe:** Çekirdek sürücüsü 0.1.91 ile RX 9070 XT, AV1'i (8/10-bit, film grain, en fazla 4096x2304) kartta çözer; aynı eklenti
> (`Navi48AV1Decoder.bundle` 0.2.1) VP9'u da (profil 0 / 2, 8/10-bit) Safari'nin GPU işleminde kartta çözer. `authenticated-root`
> kapalıysa **Safari AV1, VP9 (YouTube canlı yayınları dahil) ve H.264 / HEVC'yi hiçbir ek şey gerekmeden kartta çözer.** Ölçümler:
> YouTube'da (AV1) Safari'nin GPU işlemi ~%100'den %2,6 CPU'ya, WindowServer %30-46'dan %11'e; YouTube canlı yayında (VP9) GPU işlemi
> %62-100'den ~%4'e; 4K60 H.264 ~%4 CPU. Kurulum programı `authenticated-root` ayarını değiştirmez, yalnızca kapalıysa kullanır
> (kapatmak için: OpenCore'da `csr-active-config`'e `0x800` biti, ör. `03000000` -> `03080000`). Açıksa AV1 işlemcide çözülür, Safari
> yazılımla çizer ve VP9 / H.264 / HEVC'yi yazılımla çözer. Edge / Chrome'da VP9 zaten kartta çözülür; kullanıcı betiği yalnızca
> YouTube'un bu tarayıcılara VP9 yerine AV1 göndermesi içindir: Tampermonkey'i kurun ([Edge](https://microsoftedge.microsoft.com/addons/detail/tampermonkey/iikmkjmpaadaobahmlepeloendndfphd) / [Chrome](https://chromewebstore.google.com/detail/tampermonkey/dhdgffkkebhmkfjojejmpbldmpobfkfo)), eklenti sayfasında (Edge: `edge://extensions`, Chrome:
> `chrome://extensions`) Tampermonkey -> Ayrıntılar -> "Allow user scripts"i açın ve yukarıdaki betiği yükleyin (RDNA4 Control -> Video'daki düğme de açar). YouTube canlı
> yayınlarında AV1 yoktur, VP9 kalır (o da kartta). Kontrol: videoda sağ tık -> Stats for nerds -> `av01` / `vp09`. AV1'de 12-bit,
> 4:4:4 ve superres, VP9'da profil 1 / 3 ve 12-bit işlemcide çözülür. Geri almak için RDNA4 Uninstall.

## Repository layout

| Folder | What | Licence |
|---|---|---|
| `kernel/navi48-bringup` | `Navi48Bringup.kext`: the kernel driver (PSP, SMU, GFX, SDMA, MES, display, VCN, memory, Apple accelerator glue) | MIT / BSD-3 base, per file |
| `kernel/dcn41`, `kernel/dml` | display engine and AMD display mode library pieces | MIT (AMD) |
| `kernel/xlat12`, `kernel/shadercache` | GPU command / shader translation helpers used by the kernel | MIT |
| `kernel/navi48-bringup/firmware` | AMD firmware files from linux-firmware | AMD redistributable licence |
| `framebuffer/rdna4fb` | `RDNA4FB.kext`: the console / boot framebuffer | BSD-3-Clause |
| `accel/navi48accel` | `Navi48Accel.kext`: the accelerator personality macOS attaches to | MIT / BSD-3 |
| `metal/navi48metal` | `Navi48Metal.bundle`: the Metal driver loaded into applications and WindowServer | MIT |
| `translator/metal2vulkan` | Metal shader (AIR) -> SPIR-V translator, built as `libn48xlate.dylib` | LGPL-3.0-or-later |
| `mesa` | patches for Mesa RADV (Vulkan) on Darwin, against Mesa commit `f5cb8ee032a` | MIT |
| `video/va-bridge` | `Navi48VADriver.bundle`: the bridge between Apple's video frameworks and the card's VCN | MIT |
| `video/vtav1` | `Navi48AV1Decoder.bundle`: the VideoToolbox decoder plug-in for AV1 and VP9 (Safari, Edge, Chrome) | MIT |
| `video/av1-tools` | developer tools: decode an IVF file on the card and compare each picture with FFmpeg | MIT |
| `services` | boot-time services (boot guard, desktop start, video capabilities, application allow-list) | MIT |
| `installer` | the one-click installer, settings, report and uninstall apps | MIT |
| `tools/navi4xprobe` | a read-only identification kext for testers with new cards | MIT |
| `tools/rdna4-control` | `RDNA4 Control.app`: fan curve editor, live hot spot / fan graph and menu-bar readout, busy boost, GPU clock floor, AV1 / Safari video status (DMG in Releases) | MIT |
| `tools/youtube-av1` | `youtube-prefer-av1.user.js`: Tampermonkey script that makes YouTube send AV1 to Edge / Chrome (from wh0ami7/vcn-video-decoders) | MIT |
| `tools/adobe-amd` | Adobe AMD Fix: automatic MKL patch so Photoshop / Premiere / Media Encoder run on AMD Ryzen, re-applied after every Adobe update; optional AdobeWatch (DMG in Releases) | MIT |
| `tools/smcnavi48gpu` | `SMCNavi48GPU.kext` (VirtualSMC plugin: GPU temperatures as SMC keys) and the `n48smu` service that feeds it | MIT |
| `tools/depth10` | switch the main display between 24-bit and 30-bit colour | MIT |
| `tools/vrr` | VRR helpers: restore Adaptive-Sync on the second display after login, list a display's modes | MIT |
| `tools/n48probe` | read-only temperature, fan and display-clock readout used by **RDNA4 Report** | MIT |
| `docs` | design notes (RX 9060 XT plan, fan code review) | MIT |
| `port-0.0.982` | the earlier 0.0.982 port, kept as a record (not built or installed) | MIT |

## Building (developers)

Requirements: macOS 26 on x86_64, Xcode command-line tools, [MacKernelSDK](https://github.com/acidanthera/MacKernelSDK),
Rust (for the translator), a Mesa checkout at commit `f5cb8ee032a` with `mesa/radv-darwin.patch` applied and the files in
`mesa/new-files/` added, meson + ninja.

```bash
make -C kernel/navi48-bringup all BUILD=build MKSDK=/path/to/MacKernelSDK
```

Each component folder has its own `Makefile` or `build.sh` (the Metal bundle: `metal/navi48metal/build.sh`,
which builds `libn48xlate.dylib` from `translator/metal2vulkan` and takes the RADV library from `N48_RADV_LIB`).

Tests run on any Mac and never touch the GPU:

```bash
make test              # kernel, xlat12, Metal bundle, VA bridge, installer and services host tests
make test-translator   # the Rust shader translator (needs cargo; SPIR-V Tools' spirv-val on PATH)
make lint              # shell / Python syntax, plus shellcheck when installed
```

GitHub Actions runs the same checks on every push and pull request (`.github/workflows/ci.yml`).

Binaries are not stored in this repository (except AMD firmware files); the release DMG carries them.

## Known issues

- A short pink flash in a newly opened app (more often with HDR on) is normal: a shader is translated the first time it is needed
  and drawn pink until then; the result is saved, so it does not come back. See [Settings guide](#settings-guide-what-you-can-change).
- HDR (0.1.1): DisplayPort monitors only; a monitor on HDMI gets no HDR switch. The second display's HDR is sent as 8 bit.
- Three displays (0.1.2, first stage, RX 9070 / 9070 XT with the reference 4K monitor as the main display): the HDMI monitor runs
  at 1920 x 1080, 60 Hz only; the main display stays at 60 Hz (its 120 / 144 / 160 Hz round is not run with three displays);
  pulling the HDMI cable while macOS runs is not handled (macOS keeps the display in its list); sleep with three displays is not
  tried. Old behaviour: `sudo nvram navi48-nohdmi3=1`, then restart.
- Other makers' RX 9070 / 9070 XT boards: supported since rc5e / rc5f (power management on every board; the monitor's AUX line taken
  from the card's own route table). On a board whose AUX lines differ from its DisplayPort outputs (seen on an XFX RX 9070 XT) only
  ONE DisplayPort monitor (plus HDMI) is brought up for now. Reports from other boards are welcome (RDNA4 Report).
- RX 9060 XT (Navi 44, experimental, one tester's card): desktop with Metal, two monitors (DisplayPort + HDMI), hardware video,
  every app on its own GPU queue. The monitor's own refresh rates and hardware video at them are automatic since rc6t (75 Hz was
  proven on the tester's card with rc6q-test switches; the automatic choice has not run on an RX 9060 XT yet). Open: single frames where
  the menu bar / browser tab strip goes dark. The first time a new kind of window opens it can show a pink square for 1-1.5 s
  while its shader is translated (the public package ships no ready-made shader cache).
- Monitors the driver was not developed on (rc6t): the refresh rate menu lists the monitor's own rates from its EDID, and "Show all
  resolutions" lists smaller resolutions on monitors below 4K. Tested on ONE such monitor (1920 x 1080, DisplayPort, 60-165 Hz).
  A rate is listed only when the card's display clocks and the link the firmware trained carry it; rates a monitor describes only
  in a DisplayID block are read since rc6u; video at those rates is not tested. Still one rate only? Send RDNA4 Report.
  Off: `sudo nvram navi48-nomainrates=1`, restart.
- Second monitor (rc6u): "Show all resolutions" also lists smaller resolutions there (1600 x 900 and 1280 x 720 on a 1080p monitor,
  at every refresh rate; drawn smaller and scaled up by the card, the monitor's signal does not change). Tested on a 1080p
  DisplayPort monitor. On the RX 9070 XT's HDMI second output the monitor's own smaller EDID resolutions (1600 x 900, 1440 x 900,
  1280 x 1024, 1024 x 768, 800 x 600) are listed as real modes; not yet tried on screen. Off: `sudo nvram navi48-dp2nodown=1`.
- RX 9060 XT HDMI monitor refresh rates (rc6u, trial, untested on a card): `sudo nvram navi48-n44hdmirates=1`, restart; the HDMI
  monitor should then list its own rates. Remove with `sudo nvram -d navi48-n44hdmirates`. Results via RDNA4 Report, please.
- Only an HDMI monitor, no DisplayPort monitor (rc6v; confirmed by a user on a Sapphire RX 9060 XT, with one and with two HDMI
  monitors): on a card whose HDMI connector is on one of the first
  three transmitters (for example a Sapphire RX 9060 XT: DP, HDMI, HDMI) the HDMI monitor the firmware lit is the main display,
  so the desktop should have acceleration. It keeps the firmware's mode (no rate list, no smaller resolutions, HDR not tried);
  sleep and replugging it are not handled.
  Off: `sudo nvram navi48-nohdmimain=1`.
- Only an HDMI monitor on the reference RX 9070 XT (rc7h; kernel 0.1.130 + RDNA4FB 0.0.49): its HDMI is on the fourth transmitter
  (PHY D), which had no EDID line, so there was no picture and no Metal. Now, with exactly one back end lit and only that HDMI
  connector plugged, that monitor is the main display with Metal, and macOS draws the pointer (one display, no hardware cursor).
  Tested on this RX 9070 XT. Off: `sudo nvram navi48-nohdmid=1`.
- Sleep with a main monitor other than the reference monitor (rc6z, kernel 0.1.119; not run on such a monitor yet): no real sleep
  there, the displays turn off instead of a black screen after the wake (see point 3 above). `sudo nvram navi48-s3foreign=1` arms the
  old behaviour for development.
- A new multisample render target starts empty (rc6z, Metal 250): its first pass that loads or does not care read whatever its
  memory held before. Reported as faint shapes inside empty slots of the Logic Pro mixer; whether that is this fault is not
  confirmed. Off: `/private/tmp/n48m-nofreshmsaa`.
- RX 9060 XT, second monitor on HDMI: its own resolutions (rc6z; kernel 0.1.118 + Metal 249).
  On a user's card with rc6x-test the list and every size change worked; going from 3840 x 2160 straight to 3840 x 2400 left a
  broken picture, which Metal 249 is written to fix (not run on a card yet). With `sudo nvram navi48-n44hdmirates=1` the monitor that
  offered 1920 x 1080 only also lists what its EDID offers up to 3840 x 2400 at 60 Hz (for example 3840 x 2400, 2560 x 1600, 1920 x 1200) and the smaller sizes 1600 x 900 /
  1280 x 720. It starts at 1920 x 1080; choosing another size re-programs the HDMI output. Limit: sleep not handled.
  If the picture is lost: `sudo nvram navi48-nohdmisizes=1`, restart.
- RX 9060 XT, second monitor on HDMI: resolution changes that stay (rc7e; kernel 0.1.124 + Metal 252). Four faults from one
  user's reports, the first three confirmed fixed on that card:
  - the 25th change of a boot left the monitor without a signal: the firmware's command ring of the pre-OS stage was full. The
    driver now carries the ring over its end (42 changes in one boot worked). Off: `sudo nvram navi48-noringcarry=1`.
  - a scrambled picture for a second or two after a change: the start buffer is cleared to black before the size changes.
  - HiDPI sizes stayed black (backlight on), then every size: the Metal driver noticed the size change up to a second late and
    did not take the monitor again, and one answer of the kernel in that window switched the monitor off until the next login.
    In the user's log 23 of 23 changes came back within 0.3 to 2 seconds. Off: `sudo nvram navi48-norevokemark=1` (kernel),
    `/private/tmp/n48m-nomissask251` (Metal).
  - 800 x 600 and 640 x 480 stayed black: the Metal driver ignored picture surfaces below 1024 x 600. NOT run on a card yet.
    Off: `/private/tmp/n48m-nosmall252`.
- Applications refused by the driver ("declined ... not allow-listed" in the log; rc7e): the allow-list service switched itself
  off for good after one boot that went down before its desktop was confirmed, and an update did not switch it on again. From
  then on only the applications known at that time kept the card. Now such a boot is only noted, the list is applied as usual,
  and an old switch-off is lifted at the next boot and by every install. Applications in `/Volumes/<disk>/Applications` are
  found too. Reported with Logic Pro (missing playhead); whether this was the cause on that Mac is not confirmed.
- RDNA4 Report holds `windowserver/metal-scanout.txt` (rc7e): the display lines of the whole session, never cut.
- Update in place (rc7f): when the driver is already installed by RDNA4 Install, the new release's RDNA4 Install offers
  **Update**. You choose the EFI you start from (the one whose driver kext is running now is listed first and preselected), it
  shows the parts that differ, replaces only those, and asks for one restart. No RDNA4 Uninstall + second restart any more.
  Kept: the OpenCore backup of the first install, the signing key, Lilu, AMFIAnchor, RDNA4 Settings choices, application lists,
  driver NVRAM switches you set. Copies of replaced files: `/Library/Application Support/RDNA4/update-backup`. Details:
  [installer/README-INSTALL.md](installer/README-INSTALL.md). Installs made from rc7f on also record the EFI's partition UUID
  (cloned EFIs share one volume UUID, and disk numbers change between starts).
- Metal 3 features that were still missing (rc7f; Metal 253-264, kernel 0.1.126-0.1.128): per-thread indexed resource arrays,
  barycentric coordinates, dynamic libraries, raster order groups, programmable sample positions, pull-model interpolation,
  sparse buffers and textures (residency, min-LOD clamp), primitive motion blur for ray queries, vertex amplification, buffers
  up to 2 GiB. Each has an off switch file listed in READ FIRST.
- Metal 4 machine learning and tensors (rc7f; Metal 265-268): the machine learning encoder (runs on MetalPerformanceShadersGraph),
  tensors in shaders and made inside shaders, MetalPerformancePrimitives matmul2d and convolution2d (correct, simple loops, not
  fast in rc7f; fast since rc7g). Not done: int4/fp8.
- Fast matmul2d / convolution2d (rc7g; Metal 270): vector kernels, several columns per thread. Measured on the RX 9070 XT:
  matmul2d about 500 -> 2950-3200 GFLOP/s, convolution2d about 365 -> 1640-2040 GFLOP/s (float / half). No hardware matrix path
  on macOS for this card; this is a better software kernel.
- Cooperative tensors (rc7g; Metal 270): matmul2d / convolution2d destinations (load, store, elements, coordinates, iterators),
  cooperative inputs and reduce_rows / reduce_columns (one SIMD group). Off: `/private/tmp/n48m-nocoop270`.
- Metal 4 tensors (rc7h; Metal 271): int4 / uint4 matmul2d operands and Int4 / UInt4 tensors, uint8 cooperative tensors, bfloat on
  the fast kernels (about 131 -> 1780 GFLOP/s), faster cooperative inputs and reductions. Off (4-bit tensors): `/private/tmp/n48m-noint4271`.
- Hardware video with the main monitor at 120 or 144 Hz (rc7h; kernel 0.1.129): was decoded in software at those rates; tested at
  3840 x 2160 @ 120 and @ 143.88 Hz. Still open: video after going from 160 Hz back to 60 Hz in the same boot.
- Hardware mouse pointer on both monitors (rc7i; kernel 0.1.133-0.1.137, RDNA4FB 0.0.50-0.0.54, Navi48Accel 0.0.20-0.0.22):
  WindowServer drew the pointer itself and recomposited the whole screen on every mouse move (Photoshop on a 4K HiDPI screen lagged).
  The GOP leaves CM_CONTROL.CM_BYPASS set, and on DCN 4.01 the cursor blend is inside the CM, so a hardware cursor was invisible.
  The kernel clears it on the cursor pipes (and sets it back during every 160 Hz / rate operation), the second monitor has its own
  pipe-1 cursor. Off: `sudo nvram navi48-nocmfix=1`, `sudo nvram rdna4-hwcur2=0` (main), `sudo nvram navi48-d2cur=0` (second).
- WindowServer (rc7i; Metal 273, 274): surfaces from 4 MiB are composited from their video-memory copy (opted out only while they
  change on most uses). Off: `/private/tmp/n48m-nows273`. The rc7i frame pacing (Metal 274, at most one frame per 6 ms per display)
  broke right-click menus on the desktop and in Finder and is off by default since rc7j (Metal 276); on: `/private/tmp/n48m-pace274`.
- Chrome / Edge 158 stale tiles (rc7i; Metal 275): doubled YouTube progress bar, hover previews left on screen, black page parts.
  GPU writes of applications to surfaces of 4-16 MiB did not bump the surface seed, so WindowServer's copies were never refreshed.
  Off: `/private/tmp/n48m-nobump275`.
- 10-bit desktop (rc7k; kernel 0.1.138, RDNA4FB 0.0.55, Metal 277): the RX 9070 / 9070 XT main DisplayPort monitor offers a 30-bit
  (ARGB2101010) SDR desktop. macOS does not switch to it by itself: run `Tools/depth 30` from the DMG once (`depth` lists,
  `depth 24` goes back; source in `tools/depth10`). Off: `sudo nvram rdna4-10bit=0`. The login screen also comes up in 10-bit / HDR,
  about 6 s after the login window (kernel 0.1.141; old timing: boot-arg `navi48-loginfast=0`).
- HDR picture strength (rc7k; kernel 0.1.139/0.1.140, Metal 278/279): optional file `/Users/Shared/RDNA4/hdr-vivid` holding
  "saturation gain" in percent (e.g. `110 108`; `100 100` = as macOS draws it, the default). Off: `/private/tmp/n48m-nohdrvivid278`.
- HDR on / off while a video plays (rc7k; kernel 0.1.143, 0.1.144): a powered video engine held the display, so HDR off left the
  monitor in PQ and HDR on gave a washed-out picture. The HDR packet and the colour matrix (register writes only, no link change)
  are now written while the engine holds the display. Off: boot-arg `navi48-hdryield=0` / `navi48-hdrpkt=0`.
- Photoshop at 4K (rc7k): a late pointer update froze the 4K picture (kernel 0.1.142; off: boot-arg `navi48-curgrace=0`); text
  vanished when moved on the canvas (Metal 280: aligned copies of misaligned compute buffers that the shader only reads are no longer
  written back over the dispatch's results; off: `/private/tmp/n48m-nowr280`).
- Display rotation 90 / 180 / 270 (rc7k; RDNA4FB 0.0.56, 0.0.57).
- Safari with `authenticated-root` ON (rc7l): drawing and H.264 / HEVC on the card through a second name of the drivers under the
  CoreTypes firmlink (hard links, no copy); installer + boot guard + RDNA4 Settings / Control switch + RDNA4 Report `safari.txt`.
- League of Legends picture (rc7m; Metal 285): the game builds each pipeline with reflection and keeps only the vertex attributes
  whose buffer appears as a `vertexBuffer.N` argument; ours listed none, so every attribute was dropped. Reflection now adds one
  read-only buffer argument per vertex-descriptor buffer the vertex function uses. Off: `/private/tmp/n48m-novbarg285`.
- VRR on DisplayPort (rc7n; kernel 0.1.145-0.1.150, RDNA4FB 0.0.58-0.0.59, Navi48Accel 0.0.23): DCN DRR range per OTG (main and
  second pipe), DPCD 0x107 MSA-ignore set while on, the monitor's range from its EDID / DisplayID; macOS sees "Variable" modes
  (main: RDNA4FB rows, second display: nub rows `id | 0x1000`). The 160 Hz boot proof ignores DPCD 0x007 bit 6 (it changes with the
  monitor's Adaptive-Sync option). `com.navi48.vrrrestore` (tools/vrr) puts a second display back on its saved Variable mode after
  login. Off: boot-args `navi48-vrr=0 rdna4-vrr=0`; helper off: `/private/tmp/n48-novrrrestore`.
- WindowServer queue priority (rc7n; kernel 0.1.151): NVRAM `navi48-wsprio` bit 0 = the kernel ring WindowServer uses gets
  `CP_GFX_HQD_QUEUE_PRIORITY` 15; bit 1 = application IBs marked preemptible (tested: no gain, off by default); 16 = keep every
  boot (without it the value is used once and deleted). Default 17 on RX 9070 / 9070 XT.
- AV1 intra block copy (0.1.0; plug-in 0.2.2): `allow_intrabc` frames were refused ("AV1 frame refused (4: intrabc)" in the
  `com.navi48.va` log), browsers then reopened the decoder and lowered the quality. The parser now passes them on (the wire flag
  and the kernel's intrabc CDFs were already there); `video/va-bridge/tests/av1_media_ibc.sh` makes the test clips.
- Card name (0.1.0; Metal 286): `-[MTLDevice name]` takes the product name from the kernel's `model` on `Navi48MetalNub`, fallback
  graphics core 12.0.0 = RX 9060 XT. Off: `/private/tmp/n48m-noname286`. Non-XT cards still show the XT name.
- Sleep on other setups (0.1.0; kernel 0.1.152 / 0.1.153), off by default: the resume can light a main monitor that is not the
  reference one in its own boot mode (`navi48-s3foreign=1`; DisplayPort, HBR2 x 4), addresses the connector the monitor is really
  on (port exchange), and asks a monitor still in standby again for up to 5 s. RX 9060 XT (tester, one DisplayPort monitor): one sleep
  per boot with `navi48-s3=1`, and three sleeps in a row in one boot with `navi48-s3=2` (each wake ~3.5 s); a second display and an
  HDMI main monitor are untested there.
- HDR on every DisplayPort monitor (0.1.1; kernel 0.1.154, RDNA4FB 0.0.60, Navi48Accel 0.0.24): CoreDisplay shows the switch when
  the EDID has an HDR static-metadata block with ST 2084, the framebuffer publishes an `IOFBTimingRange` with HDR10 and each mode
  has a twin with the same detailed timing and dynamic range HDR10. Main display: a monitor's own list gets a twin per row once
  its EDID came over AUX (RDNA4FB), and the kernel sends the HDR packet at the depth the link really runs. Second display: the
  kernel nub lists a twin per row (`N48_DM4_HDR`, id bit 0x2000) once the aux kext says it answers them (`N48_DTR_AUX_HDR`);
  Navi48Accel answers their timing and the range; the packet goes to the second link's own encoder (`dcn/navi48_dp2_hdr.inc`,
  state in the kernel property `Navi48,HDR2`), 8 bpc, and is taken down before every operation on that link. Off: `navi48-hdr2=0`.
- HDR off with an SDR notice (0.1.2; kernel 0.1.155): when macOS turns HDR off, the HDR static-metadata packet first carries
  EOTF 0 (SDR) for 2 s and only then stops, on the main display (SDP on the DisplayPort stream) and on the second display; a
  monitor that keeps its last HDR state when the packet just disappears goes back to SDR this way.
- Third display (0.1.2; kernel 0.1.156-0.1.158, desktop service): with the second DisplayPort display live, the boot HDMI stage
  (pipe 2 / OTG2 / PHY D, typed 1920 x 1080 at 60 Hz, display index 1) runs on top of it; its firmware command templates go
  through the second display engine's sender because the DAL firmware is already loaded. Three framebuffers are adopted; the
  main display's rate round is not armed in this layout (`Navi48,BootRates` says so), and the main display's HDR look is driven
  from the VRR tick then (0.1.158; not tried with three displays yet). `startup.py` accepts three displays for the boot receipt.
  Off: NVRAM `navi48-nohdmi3=1`.
- Rotation on the second display (0.1.2; Navi48Accel 0.0.25): the second display's framebuffer answers the rotation calls the
  way RDNA4FB does for the main display; while rotated the hardware pointer is off (macOS draws it). Off: NVRAM `navi48-rotate2=0`.
- A 4K monitor at "looks like 3008 x 1692" makes WindowServer draw 6016 x 3384 FP16 frames at 160 Hz (about 11 ms of GPU time per
  frame, more than the 6.25 ms a 160 Hz frame has): the desktop can stutter. The default 4K size is far lighter.
- Metal 4 queue `signalEvent` (rc7g; Metal 270): was dropped when the work took longer than 250 ms (a first pipeline compile), and the
  app waited forever; now it waits up to 30 s. Off: `/private/tmp/n48m-nosigwait270`.
- Electron / older Chromium apps: WebGL and OpenGL drew magenta (rc7f; Metal 269): their GPU process gets no user cache
  directory, and no OpenGL shader was translated. Now translated in memory. Checked with Electron 12. Off: `/private/tmp/n48m-nonoucd269`.
- Kernel 0.1.125: memory the card gave back is held 15 s and checked before macOS reuses it (up to 3 GiB for those 15 s), a check
  against a rare crash under heavy load on the test machine. Old behaviour: `sudo nvram navi48-quarnarrow=1`, restart.
- Updating keeps the choices made in RDNA4 Settings (installer from rc6z on): RDNA4 Uninstall saves the fan settings and, on
  the RX 9060 XT, the test step; the next RDNA4 Install on the same card puts them back. Before, every update set the RX 9060 XT
  back to step 4, which means software video and a 200 MHz graphics clock until the step was picked again. The first update from
  an older version still needs the step picked once (RDNA4 Settings > RX 9060 XT test step).
- Main DisplayPort monitor black at its top rate (rc6v, untested on that monitor): a rate is listed only if the link carries it at
  the firmware's colour depth or at 8 bits per colour; in the second case the stream is set to 8 bits for that rate (example: a
  2560 x 1440 144 Hz monitor the firmware started at 10 bits on HBR2 now gets 144 Hz at 8 bits). Such rates not listed:
  `sudo nvram navi48-mainnodepth=1`.
- Sleep: power-button wake only (mouse / keyboard do not wake it); RX 9060 XT: works since 0.1.0, off by default (point 3). With two monitors of the SAME size a
  wake can still leave the main monitor frozen (the frame filter cannot tell them apart yet): restart.
- Safari uses the card only with `authenticated-root` disabled (see [AV1 hardware decoding](#av1-hardware-decoding-youtube-safari-edge)); otherwise it draws and decodes video in software.
- Application allow-list: from kernel 0.1.92 it holds 1024 apps (128 before) and is filled by priority, not alphabetically:
  your own entries first, then GPU helpers, browsers, video services and RDNA4 apps, then everything else; uninstallers,
  licence tools, updaters and script applets are skipped. Your list survives RDNA4 Uninstall / Install. An app that still
  draws without the GPU (white windows, very slow UI) can be added by its process name (as in Activity Monitor):
  `sudo /usr/local/navi48/python/bin/python3 -I -B /usr/local/navi48/apps/apps2.py --allow "UAD Console"`
  (`--deny "Name"` removes one, `--status` shows what reached the driver and what was left out).
- Video decoding needs the card's CPU window (BAR0) at 1 GiB: OpenCore `Booter -> Quirks -> ResizeAppleGpuBars = 10`. With `0`
  macOS gives the card only 256 MiB and AV1 / VP9 / 4K video falls back to software in every browser (a 9060 XT tester: fixed by
  0 -> 10). From rc6b RDNA4 Install sets it to 10 (shown in its plan; RDNA4 Uninstall puts the old value back). Keep
  `UEFI -> Quirks -> ResizeGpuBars = -1` and Above 4G Decoding / Resizable BAR on (or Auto) in the firmware.
- Releases so far are development builds (no project signature yet).

## Contributing

See [CONTRIBUTING.md](CONTRIBUTING.md). Bug reports: attach the zip from **RDNA4 Report** (it contains no serial numbers,
user names or other logs).

## Credits

This work stands on: the Navi48 / Cobalt64 bring-up bases, RDNA4FB (Sunneva N. Mariu), Mesa RADV, metal2vulkan
(Anees Iqbal) with NullMoth Systems' changes, AMD's open Linux amdgpu driver and firmware, Lilu, OpenCore and AMFIAnchor
(acidanthera, b00t0x), rcodesign (Gregory Szorc). See [THIRD-PARTY.md](THIRD-PARTY.md).

AV1 / VP9 hardware decoding: the AV1 parser, the VideoToolbox plug-in structure (AV1 and VP9) and the YouTube user script are based
on **[wh0ami7/vcn-video-decoders](https://github.com/wh0ami7/vcn-video-decoders)** by **DrogaBox** and **Izzy** (MIT licence,
[LICENSES/vcn-video-decoders-MIT-LICENSE.txt](LICENSES/vcn-video-decoders-MIT-LICENSE.txt)). Thank you!

> **Türkçe:** AV1 / VP9 donanım çözme için AV1 ayrıştırıcısı, VideoToolbox eklentisinin yapısı ve YouTube betiği
> [wh0ami7/vcn-video-decoders](https://github.com/wh0ami7/vcn-video-decoders) projesinden (DrogaBox ve Izzy, MIT lisansı) alınmıştır. Teşekkürler!

No Apple software is included in this repository.
