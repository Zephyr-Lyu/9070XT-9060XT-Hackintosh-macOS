> ### Support
> **If this project helps you, a small donation would mean a lot: I'd like to buy a plane ticket to spend New Year's with my family. Thank you! 🙂**
>
> **PayPal:** [☕ $5](https://paypal.me/EdenEko/5USD) · [$10](https://paypal.me/EdenEko/10USD) · [$15](https://paypal.me/EdenEko/15USD) · [$20](https://paypal.me/EdenEko/20USD) · [any amount](https://paypal.me/EdenEko)
>
> **USDT (TRC20 / Tron): `TNgv4mS487ehi96rg5TF5Lgij9fbtASXMM`**
>
> **Send USDT on the TRC20 (Tron) network only; funds sent on another network can be lost.**

# RDNA4 driver for macOS (AMD Radeon RX 9070 / 9070 XT / RX 9060 XT)

An open driver stack that runs the macOS 26 (Tahoe) desktop on an AMD RDNA4 graphics card in an OpenCore PC:
kernel driver, display, Metal, video decode and encode, with a one-click installer.

> **Download:** the installer DMG is on the [Releases](../../releases/latest) page (`RDNA4-macOS-0.1.4.dmg`).
> **macOS 27.2 (Golden Gate, NullMoth Liberator):** the driver for the RX 9070 / 9070 XT on macOS 27 (package 0.1.4, built from this repo's 0.1.3 source) is in its own repo: [9070XT-Hackintosh-macOS27](https://github.com/ekremx25/9070XT-Hackintosh-macOS27) (one-click installer run from macOS 26; Liberator updates need no manual steps).
>
> It installs on an **RX 9070 / RX 9070 XT** (proven on the developer's machine) and on an **RX 9060 XT** (experimental: desktop, Metal and two monitors work on a tester's card; open issues: [Known issues](docs/KNOWN_ISSUES.md)). Read `READ FIRST.txt` in the DMG before you install, and **back up your EFI folder to a USB stick first**: the installer edits your OpenCore `config.plist` (it keeps a backup and adds a boot-menu entry that restores it).
>
> **Türkçe:** RX 9070 / 9070 XT ve RX 9060 XT için macOS (Hackintosh) sürücüsü. Kurulum DMG'si [Releases](../../releases/latest) sayfasında. Kurmadan önce EFI klasörünüzü bir USB belleğe yedekleyin ve DMG'deki `READ FIRST.txt` dosyasını okuyun. **macOS 27.2 (Golden Gate):** RX 9070 / 9070 XT için aynı 0.1.2 sürücüsü ayrı depoda: [9070XT-Hackintosh-macOS27](https://github.com/ekremx25/9070XT-Hackintosh-macOS27). RX 9070 XT'de kanıtlandı; RX 9060 XT deneysel (masaüstü, Metal ve iki monitör çalışıyor). Kendi sorumluluğunuzdadır.
> Kurulum ve ilk açılış: [docs/INSTALL.md](docs/INSTALL.md) · Ayarlar (HDR, 10 bit, fanlar): [docs/SETTINGS.md](docs/SETTINGS.md) · Bilinen sorunlar: [docs/KNOWN_ISSUES.md](docs/KNOWN_ISSUES.md) · Sürüm notları: [CHANGELOG.md](CHANGELOG.md)
>
> **中文：** 安装与首次启动见 [docs/INSTALL.md](docs/INSTALL.md)；HDR、10 位桌面、色彩、旋转、风扇及各开关的设置方法见 [docs/SETTINGS.md](docs/SETTINGS.md)（含中文）。

![League of Legends on an RX 9070 XT under macOS Tahoe 26.7.3 (4K, 196 FPS)](docs/images/lol-rx9070xt.jpg)
*League of Legends on an RX 9070 XT, macOS Tahoe 26.7.3, 4K: 196 FPS (rc7m, Metal 285).*

## Documentation

| Read this | When |
|---|---|
| [Install and first start](docs/INSTALL.md) | before you install: what the installer changes, the first boot, busy boost |
| [Settings guide](docs/SETTINGS.md) | HDR, 10-bit, colours, rotation, VRR, fans, Safari, AV1, switches back to older behaviour |
| [Known issues](docs/KNOWN_ISSUES.md) | something does not work: check here first |
| [Changelog](CHANGELOG.md) | what each release changed |
| [Repository layout and building](docs/BUILDING.md) | developers: folders, licences, how to build and test |
| [Releases: how they are made and checked](docs/RELEASE.md) | what is in the DMG, where each file comes from, how to verify it against this source |
| [Contributing](CONTRIBUTING.md) | reporting a problem, testing a new card, sending a change |
| [Security](SECURITY.md) | what the install changes in macOS security, reporting a vulnerability |

## What works (proven on an RX 9070 XT, macOS 26.7.2)

| Area | State |
|---|---|
| Desktop | WindowServer on the card (Metal), AMFI and SIP left on (each Mac signs its own Metal bundle) |
| Displays | DisplayPort 4K at 160 Hz + a second monitor at 165 Hz, whichever of the two is the main display (0.1.4); modes and rates from the monitor's EDID; HDMI 2.0 up to 165 Hz |
| Hot-plug | second monitor plugged / unplugged / moved while running, also while a video plays; optional (0.1.4, off by default): the 4K main monitor moved to another DisplayPort output while running, see [Settings guide](docs/SETTINGS.md) |
| Metal | Metal 3 for apps (Metal 4 layer for applications), OpenGL through Apple's GL-on-Metal renderer |
| WebGL | Google Maps (vector map) in Edge: 3D textures and their mipmaps, MSAA, integer vertex attributes (Navi48Metal 231-234) |
| Scaled HiDPI | 4K in a scaled mode (e.g. 3008x1692): only finished frames reach the screen (glass sidebars no longer flicker; Navi48Metal 235) |
| Video decode | H.264, HEVC (Main / Main10), VP9 on the card's VCN; Edge, Brave, Firefox, VLC, QuickTime. AV1 (8/10-bit, up to 4096x2304) in Safari and Edge; Safari also VP9 (YouTube live) and H.264 / HEVC on the card, see [AV1 hardware decoding](docs/SETTINGS.md#av1-hardware-decoding-youtube-safari-edge) |
| Video encode | H.264 and HEVC hardware encoders through VideoToolbox (OBS, ffmpeg `*_videotoolbox`) |
| Fans | the card's own curve by default; Quiet / Cool presets and "fans always on" in RDNA4 Settings; a custom five-point curve (NVRAM `navi48-fan-curve`) verified on the card |
| Temperatures | hot spot and fan in the accelerator's statistics (always); edge / memory / power from the driver's reading when the video engine is idle; SMC keys for iStat Menus through `tools/smcnavi48gpu` |
| RX 9060 XT (Navi 44) | experimental: desktop, Metal and two monitors work on a tester's card; see [Known issues](docs/KNOWN_ISSUES.md) |

Known issues: see [Known issues](docs/KNOWN_ISSUES.md).

## Install

Download the DMG from [Releases](../../releases/latest), read `READ FIRST.txt` in it, **back up your EFI folder to a USB stick**,
open **RDNA4 Install** and follow the steps. Everything the installer changes, the manual way and what to expect on the
first boot: [docs/INSTALL.md](docs/INSTALL.md).

### Special thanks / 特别感谢
- **Roigo**: thank you for testing and for your help.
- 特别感谢 **moka6483** 的测试与帮助。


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
