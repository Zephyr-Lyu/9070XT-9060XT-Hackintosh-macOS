> ### Support
> **If this project helps you, a small donation would mean a lot: I'd like to buy a plane ticket to spend New Year's with my family. Thank you! 🙂**
>
> **USDT (TRC20 / Tron): `TNgv4mS487ehi96rg5TF5Lgij9fbtASXMM`**
>
> **Send USDT on the TRC20 (Tron) network only; funds sent on another network can be lost.**

> **Download:** the installer DMG is on the [Releases](../../releases/latest) page (`RDNA4-macOS-0.1.0-rc5c.dmg`).
> It installs on an **RX 9070 / RX 9070 XT** (proven on the developer's machine) and on an **RX 9060 XT** (experimental: desktop,
> Metal and two monitors work on a tester's card; open issues below). Read `READ FIRST.txt` in the DMG before you install, and
> **back up your EFI folder to a USB stick first**: the installer edits your OpenCore `config.plist` (it keeps a backup and adds a
> boot-menu entry that restores it).
>
> **Türkçe:** RX 9070 / 9070 XT ve RX 9060 XT için macOS (Hackintosh) sürücüsü. Kurulum DMG'si [Releases](../../releases/latest)
> sayfasında. Kurmadan önce EFI klasörünüzü bir USB belleğe yedekleyin ve DMG'deki `READ FIRST.txt` dosyasını okuyun.
> RX 9070 XT'de kanıtlandı; RX 9060 XT deneysel (masaüstü, Metal ve iki monitör çalışıyor). Kendi sorumluluğunuzdadır.

### Special thanks / 特别感谢
- **Roigo**: thank you for testing and for your help.
- **Lockwood**: thank you for your help.
- 特别感谢 **moka6483** 的测试与帮助。

## Good to know before you start

**1. The first boot after installing: wait about 3 minutes before you open apps.**
The driver gives the GPU only to applications on its allow-list. On the very first boot after the install that list reaches the driver
about 2-3 minutes after the desktop appears. An app opened before that (a login item, or an app macOS reopens by itself, such as
Premiere Pro, Steam or a browser) starts **without the GPU**: white or empty windows, a "GPU not supported" warning, or the app closes.
**Fix: quit it (Cmd+Q) and open it again.** From the second boot on, the apps already installed get the GPU from the first second, and
an app you install later is added within about 30 seconds. The same one-time wait happens once after a boot that did not finish
cleanly (power cut, forced restart).

**2. Block AV1 video in Chrome / Edge / Brave / Opera (YouTube).**
The card decodes **H.264, HEVC and VP9** in hardware. **AV1 has no hardware path on macOS for Intel/AMD Macs**, so when YouTube sends
AV1, Chromium browsers decode it on the CPU: high CPU use, dropped frames, a hot and loud Mac. Make YouTube send VP9 instead:
- **Chrome, Edge, Brave, Opera:** install the **[enhanced-h264ify](https://chromewebstore.google.com/detail/enhanced-h264ify/omkfmpieigblcllmkgbflkikinpkodlk)** extension (Chrome Web Store; Edge, Brave and Opera install Chrome Web Store extensions too) and in its options tick **only
  "Block AV1"**. Leave H.264, VP8 and VP9 allowed: VP9 is what gives you 4K / 1440p in hardware.

  <img src="docs/images/enhanced-h264ify-block-av1.png" alt="enhanced-h264ify options: only Block AV1 ticked" width="300">

- **Firefox:** open `about:config` and set `media.av1.enabled` to `false`.
- **Safari:** nothing to do; Safari decodes through macOS's VideoToolbox, which offers no AV1 here, so YouTube does not send it AV1.

Reload the YouTube tab afterwards. "Stats for nerds" (right-click the video) should show `vp09` instead of `av01`.

**3. Sleep (RX 9070 / 9070 XT): wake with the POWER BUTTON.** Apple menu > Sleep really puts the Mac to sleep, as often as you
like (rc5c). **Press the power button once (short) to wake it; mouse and keyboard do not wake it.** Both monitors and 160 Hz
come back after about 10 seconds. If a wake ever ends with black screens, hold the power button to restart: that one next boot
keeps the Mac awake, the boot after it sleeps again. Only one real sleep per boot: `sudo nvram navi48-s3one=1`. Turn sleep off
with `sudo nvram navi48-s3=0` (restart), back on with `sudo nvram navi48-s3=2`. RX 9060 XT: no sleep yet (never tested there).

### Türkçe: Başlamadan önce bilinmesi gerekenler

**1. Kurulumdan sonraki ilk açılışta uygulamaları açmadan önce yaklaşık 3 dakika bekleyin.** Sürücü GPU'yu yalnızca izin listesindeki
uygulamalara verir. Kurulumdan sonraki ilk açılışta bu liste, masaüstü geldikten 2-3 dakika sonra sürücüye ulaşır. Bundan önce açılan
bir uygulama (oturumla açılanlar ya da macOS'un kendiliğinden yeniden açtığı Premiere Pro, Steam, tarayıcı gibi) **GPU'suz** başlar:
beyaz/boş pencere, "GPU desteklenmiyor" uyarısı ya da kapanma. **Çözüm: uygulamayı kapatıp (Cmd+Q) yeniden açın.** İkinci açılıştan
itibaren kurulu uygulamalar ilk saniyeden GPU alır; sonradan kurduğunuz bir uygulama da yaklaşık 30 saniye içinde listeye eklenir.
Düzgün kapanmayan bir açılıştan sonra (elektrik kesintisi, zorla yeniden başlatma) bu bekleme bir kez daha olur.

**2. Chrome / Edge / Brave / Opera'da AV1 videoyu engelleyin (YouTube).** Kart **H.264, HEVC ve VP9**'u donanımda çözer. **AV1'in
Intel/AMD Mac'lerde macOS'ta donanım yolu yok**; YouTube AV1 gönderdiğinde Chromium tarayıcılar işlemciyle çözer: yüksek işlemci
kullanımı, kare atlama, ısınan ve fanı bağıran Mac. Çözüm:
- **Chrome, Edge, Brave, Opera:** Chrome Web Mağazası'ndan **[enhanced-h264ify](https://chromewebstore.google.com/detail/enhanced-h264ify/omkfmpieigblcllmkgbflkikinpkodlk)** eklentisini kurun (Edge, Brave ve Opera da Chrome Web Mağazası eklentilerini kurabilir) ve ayarlarında **sadece "Block AV1"**
  kutusunu işaretleyin. H.264, VP8 ve VP9'u engellemeyin: 4K / 1440p'yi donanımda veren VP9'dur.

  <img src="docs/images/enhanced-h264ify-block-av1.png" alt="enhanced-h264ify ayarları: sadece Block AV1 işaretli" width="300">

- **Firefox:** `about:config` sayfasında `media.av1.enabled` değerini `false` yapın.
- **Safari:** bir şey gerekmez; Safari macOS'un VideoToolbox'ını kullanır, o da burada AV1 sunmadığı için YouTube Safari'ye AV1 göndermez.

Ardından YouTube sekmesini yenileyin. Videoya sağ tıklayıp "İstatistikler"de `av01` yerine `vp09` görmelisiniz.

**3. Uyku (RX 9070 / 9070 XT): GÜÇ TUŞUYLA uyandırın.** Apple menüsü > Uyut Mac'i gerçekten uyutur, istediğiniz kadar (rc5c).
**Uyandırmak için güç tuşuna bir kez kısa basın; fare ve klavye uyandırmaz.** İki monitör ve 160 Hz yaklaşık 10 saniyede geri gelir.
Bir uyanma kara ekranla biterse güç tuşuna basılı tutup yeniden başlatın: sonraki tek açılış Mac'i uyutmaz, ondan sonraki yine
uyutur. Açılış başına tek gerçek uyku: `sudo nvram navi48-s3one=1`. Uykuyu kapatmak: `sudo nvram navi48-s3=0` (yeniden başlatın),
açmak: `sudo nvram navi48-s3=2`. RX 9060 XT: uyku henüz yok (o kartta hiç denenmedi).

# RDNA4 driver for macOS (AMD Radeon RX 9070 / 9070 XT, RX 9060 XT in progress)

An open driver stack that runs the macOS 26 (Tahoe) desktop on an AMD RDNA4 graphics card in an OpenCore PC:
kernel driver, display, Metal, video decode and encode, with a one-click installer.

> **Status: release candidate, tested on ONE machine.** Everything marked *proven* below ran on the developers'
> RX 9070 XT with two monitors. Other cards, boards and monitors have not been tested yet. Testers are very welcome.

## What works (proven on an RX 9070 XT, macOS 26.7.2)

| Area | State |
|---|---|
| Desktop | WindowServer on the card (Metal), AMFI and SIP left on (each Mac signs its own Metal bundle) |
| Displays | DisplayPort 4K at 160 Hz + a second monitor at 165 Hz; modes and rates from the monitor's EDID; HDMI 2.0 up to 165 Hz |
| Hot-plug | second monitor plugged / unplugged / moved while running, also while a video plays |
| Metal | Metal 3 for apps (Metal 4 layer for applications), OpenGL through Apple's GL-on-Metal renderer |
| WebGL | Google Maps (vector map) in Edge: 3D textures and their mipmaps, MSAA, integer vertex attributes (Navi48Metal 231-234) |
| Scaled HiDPI | 4K in a scaled mode (e.g. 3008x1692): only finished frames reach the screen (glass sidebars no longer flicker; Navi48Metal 235) |
| Video decode | H.264, HEVC (Main / Main10), VP9 on the card's VCN; Edge, Brave, Firefox, VLC, QuickTime |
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
| `services` | boot-time services (boot guard, desktop start, video capabilities, application allow-list) | MIT |
| `installer` | the one-click installer, settings, report and uninstall apps, release builder | MIT |
| `tools/navi4xprobe` | a read-only identification kext for testers with new cards | MIT |
| `tools/rdna4-control` | `RDNA4 Control.app`: fan curve editor, live hot spot / fan graph and menu-bar readout, busy boost, GPU clock floor (DMG in Releases) | MIT |
| `tools/adobe-amd` | Adobe AMD Fix: automatic MKL patch so Photoshop / Premiere / Media Encoder run on AMD Ryzen, re-applied after every Adobe update; optional AdobeWatch (DMG in Releases) | MIT |
| `tools/smcnavi48gpu` | `SMCNavi48GPU.kext` (VirtualSMC plugin: GPU temperatures as SMC keys) and the `n48smu` service that feeds it | MIT |
| `docs` | design notes (RX 9060 XT plan, fan code review) | MIT |

## Building (developers)

Requirements: macOS 26 on x86_64, Xcode command-line tools, [MacKernelSDK](https://github.com/acidanthera/MacKernelSDK),
Rust (for the translator), a Mesa checkout at commit `f5cb8ee032a` with `mesa/radv-darwin.patch` applied and the files in
`mesa/new-files/` added, meson + ninja.

```bash
make -C kernel/navi48-bringup all BUILD=build MKSDK=/path/to/MacKernelSDK
```

Each component folder has its own `Makefile` or `build.sh`; host-side unit tests live in each `tests/` folder.
`installer/build-release.sh` assembles a release from built components (see the comments at its top).

Binaries are not stored in this repository (except AMD firmware files); the release DMG carries them.

## Known issues

- Tested on one RX 9070 XT machine with two monitors (a 4K DisplayPort monitor and a 1080p DP / HDMI monitor).
- Other makers' RX 9070 / 9070 XT boards: supported since rc5e / rc5f (power management on every board; the monitor's AUX line taken
  from the card's own route table). On a board whose AUX lines differ from its DisplayPort outputs (seen on an XFX RX 9070 XT) only
  ONE DisplayPort monitor (plus HDMI) is brought up for now. Reports from other boards are welcome (RDNA4 Report).
- RX 9060 XT (Navi 44, experimental, one tester's card): desktop with Metal, two monitors (DisplayPort + HDMI), hardware video,
  every app on its own GPU queue. Open: the main monitor stays at the refresh rate the firmware set (for example 120 Hz on a
  180 Hz monitor: the rate list for monitors the driver was not tuned on is written but not yet tested), and single frames where
  the menu bar / browser tab strip goes dark. The first time a new kind of window opens it can show a pink square for 1-1.5 s
  while its shader is translated (the public package ships no ready-made shader cache).
- Sleep: power-button wake only (mouse / keyboard do not wake it); RX 9060 XT: no sleep yet. With two monitors of the SAME size a
  wake can still leave the main monitor frozen (the frame filter cannot tell them apart yet): restart.
- Safari does not use the card.
- Short stalls (100 - 260 ms) can still happen when switching browser tabs; part of it is the browser's own work.
- Releases so far are development builds (no project signature yet).

## Contributing

See [CONTRIBUTING.md](CONTRIBUTING.md). Bug reports: attach the zip from **RDNA4 Report** (it contains no serial numbers,
user names or other logs).

## Credits

This work stands on: the Navi48 / Cobalt64 bring-up bases, RDNA4FB (Sunneva N. Mariu), Mesa RADV, metal2vulkan
(Anees Iqbal) with NullMoth Systems' changes, AMD's open Linux amdgpu driver and firmware, Lilu, OpenCore and AMFIAnchor
(acidanthera, b00t0x), rcodesign (Gregory Szorc). See [THIRD-PARTY.md](THIRD-PARTY.md).

No Apple software is included in this repository.
