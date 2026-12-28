<a id="top"></a>

<div align="center">

**English** · [Türkçe](README.tr.md) · [中文](README.zh-CN.md)

<img src="docs/images/cover.jpg" width="100%" alt="AMD Radeon RDNA 4 · macOS Tahoe · OpenCore">

# <img src="docs/images/mark.svg" width="34" alt=""> RDNA 4 for macOS

An open-source graphics driver for AMD Radeon RX 9070, RX 9070 XT and RX 9060 XT on macOS Tahoe 26 with OpenCore.

**[Downloads](#downloads) &nbsp; · &nbsp; [Install or update](#install) &nbsp; · &nbsp; [Features](#features) &nbsp; · &nbsp; [Tested cards](#boards) &nbsp; · &nbsp; [Documentation](#docs)**

[![Latest release](https://img.shields.io/github/v/release/ekremx25/9070XT-9060XT-Hackintosh-macOS?style=flat-square&color=ED1C24&label=release)](https://github.com/ekremx25/9070XT-9060XT-Hackintosh-macOS/releases/latest)
[![Downloads](https://img.shields.io/github/downloads/ekremx25/9070XT-9060XT-Hackintosh-macOS/total?style=flat-square&color=007AFF)](https://github.com/ekremx25/9070XT-9060XT-Hackintosh-macOS/releases)
[![Stars](https://img.shields.io/github/stars/ekremx25/9070XT-9060XT-Hackintosh-macOS?style=flat-square&logo=github&color=8957E5)](https://github.com/ekremx25/9070XT-9060XT-Hackintosh-macOS/stargazers)
[![CI](https://img.shields.io/github/actions/workflow/status/ekremx25/9070XT-9060XT-Hackintosh-macOS/ci.yml?branch=main&style=flat-square&label=CI)](https://github.com/ekremx25/9070XT-9060XT-Hackintosh-macOS/actions/workflows/ci.yml)
[![License](https://img.shields.io/badge/license-MIT%20%2B%20third--party-blue?style=flat-square)](THIRD-PARTY.md)

</div>

<a id="downloads"></a>

## 📦 Downloads

**v1.0.1** · The card rests at the desktop, a safer wake, Shadow of the Tomb Raider, X-Plane 12 and Apple Photos.

| File | Purpose |
|---|---|
| 📥 [RDNA4-macOS-1.0.1.dmg](https://github.com/ekremx25/9070XT-9060XT-Hackintosh-macOS/releases/download/v1.0.1/RDNA4-macOS-1.0.1.dmg) | **Driver installer** for a first install or update |
| 🔐 [SHA256SUMS-1.0.1.txt](https://github.com/ekremx25/9070XT-9060XT-Hackintosh-macOS/releases/download/v1.0.1/SHA256SUMS-1.0.1.txt) | Verify the driver DMG before opening it |
| 🎛️ [RDNA4-Control-1.18.5.dmg](https://github.com/ekremx25/9070XT-9060XT-Hackintosh-macOS/releases/download/v1.0.1/RDNA4-Control-1.18.5.dmg) | Optional · GPU monitoring and tuning |
| 🧩 [Adobe-AMD-Fix-1.2.dmg](https://github.com/ekremx25/9070XT-9060XT-Hackintosh-macOS/releases/download/v1.0.1/Adobe-AMD-Fix-1.2.dmg) | Optional · Adobe apps on Ryzen systems |

[Release notes](https://github.com/ekremx25/9070XT-9060XT-Hackintosh-macOS/releases/tag/v1.0.1)

<details>
<summary>Release highlights and changes by GPU</summary>

- **New in 1.0.1** — The graphics core rests at the desktop: on one RX 9070 XT the draw went from 108–122 W to 47–50 W (#37). The display clocks are set before the displays are lit after a wake, because the 4K main display had stayed black once. Shadow of the Tomb Raider has no black patches, X-Plane 12 is found and lit, Apple Photos draws on the card, and a busy Mac fails the start-up check less easily. The first two were run on RX 9070 XT cards only so far. [Full list](CHANGELOG.md#101)
- **Overclocking page in RDNA4 Control** — Set the card's power limit (in percent or watts), highest GPU clock, highest VRAM clock (RX 9070 family) and a lower voltage, and see clocks, voltage, watts and temperatures on the same page. The driver takes nothing outside the card's own limits. The power limit applies at once; voltage, clocks and VRAM after a restart. If the Mac freezes or is forced off, the card starts at its stock values next time.
- **Profiles that switch with the app** — Up to eight profiles, each with its own power limit, highest and lowest GPU clock and busy boost. A profile takes over when its app starts and ends with it. With a DisplayPort main monitor above 60 Hz this also works while a video plays, and the video goes on; at 60 Hz the change can wait for the video. RDNA4 Control must be running. The idea and the layout come from [LACT](https://github.com/ilya-zlobintsev/LACT) for Linux; the code is our own.
- **Smart busy boost** — A third setting beside Off and Always: games and heavy programs keep the card at full clock, browsers and video do not. An update keeps your setting; choose Smart on the Overclocking page. It no longer needs a restart.
- **Metal speed** — Since the versions of 6 December, window drawing made the card rest between two bursts of work, which cost about 5 % in Geekbench 7. That is fixed.
- **3D pages in the browser (fix of 26 December, Metal 312)** — WebGL games with a lit scene and one shadow map stayed black and slowed the whole desktop down. Fixed under the same version number: RDNA4 Install shows Metal 312 when your download has it.
- **RDNA4 Control 1.18.5** — New window, a panel in the menu bar with the readings you choose, a Zero RPM switch, and Turkish, Japanese and Chinese texts beside English. Fan changes apply after a restart.
- **Known issues** — Tested on one RX 9070 XT only, among others with Rise of the Tomb Raider and Euro Truck Simulator 2; not on an RX 9060 XT. If the driver cannot find a card's limits, the overclocking settings stay off there. Too low a voltage or too high a clock can freeze the Mac; it froze once in our tests, with -60 mV and a raised VRAM clock. Go in small steps. The screen can go black for a moment when HDR is turned on.
- **Installation** — Keep a bootable EFI backup. Verify the downloads with `SHA256SUMS-1.0.1.txt`, open `RDNA4-macOS-1.0.1.dmg`, run RDNA4 Install and restart. If macOS asks, allow the system extensions in System Settings > Privacy & Security before you restart. The new pages need `RDNA4-Control-1.18.5.dmg`: drag the app into Applications and replace the old one. Adobe AMD Fix 1.2 is optional and unchanged.

**The full list of what is new in 0.10.10 is in the [changelog](CHANGELOG.md#01010).** What came with 0.10.9 (OpenGL with far less work per draw, HDMI on XFX cards) and 0.10.8 (smooth windows, hardware video with one monitor, faster Vulkan games) is in the [changelog](CHANGELOG.md).

</details>

<p align="right"><a href="#top">↑ Back to top</a></p>

<a id="gpu"></a>

## 🖥️ Overview

| Card | Status |
|---|---|
| 🟢 **RX 9070 XT** (Navi 48) | Tested on the developer’s system with 4K at 160 Hz and 1080p at 165 Hz over DisplayPort. |
| ⚪ **RX 9070** (Navi 48) | The board reports below cover the XT model. No separate RX 9070 result is listed. |
| 🟠 **RX 9060 XT** (Navi 44) | **Experimental** · Testers have run desktop, Metal, hardware video and DisplayPort + HDMI on specific boards. Monitor routing and refresh-rate limits remain board-dependent |

Read the current release notes and [known issues](docs/KNOWN_ISSUES.md) for your card and display layout.

<p align="right"><a href="#top">↑ Back to top</a></p>

<a id="requirements"></a>

## 📋 Requirements

- An OpenCore PC with an AMD Radeon RX 9070, RX 9070 XT or RX 9060 XT.
- macOS 26 Tahoe. The recorded test systems use 26.7.2 to 26.7.5.
- About 2 GB of free disk space, an administrator account and a working EFI backup on a USB stick.
- RDNA4 Install requires OpenCore `Misc → Security → Vault` to be `Optional` for installation and updates.

> [!WARNING]
> AMFI stays enabled. For a fresh install, the installer checks write access to `/Library/GPUBundles`. It does not require an exact `csr-active-config` value. The [documented configuration](installer/README-INSTALL.md) relaxes SIP protections for kext signing and filesystem access. Do not change SIP just to play videos. [Security details](SECURITY.md)

The macOS 27 port has its own release history and installation instructions. [macOS 27 repository](https://github.com/ekremx25/9070XT-Hackintosh-macOS27)

<p align="right"><a href="#top">↑ Back to top</a></p>

<a id="install"></a>

## 🛠️ Install or update

![Check the DMG, back up EFI, install and restart](docs/images/install-en.svg)

The installer modifies your OpenCore `config.plist`, keeps a backup and adds a recovery entry to the boot menu. Disable conflicting RDNA4 drivers or GPU patches before installing. [Installation guide](docs/INSTALL.md) · [Manual installation](installer/README-INSTALL.md#manual-install-for-experts)

1. Download the DMG and its versioned checksum file from the release page. Check the DMG's SHA-256 against that file.
2. Read `READ FIRST.txt` in the DMG and back up your EFI folder to a USB stick.
3. Open **RDNA4 Install**. If macOS blocks it, use the steps in the installation guide. For an existing installation, choose **Update**.
4. Review the changes, enter your password in macOS's dialog and restart. If macOS requests approval for RDNA4FB, allow it in **System Settings -> Privacy & Security**.
5. After the first boot, wait about three minutes before opening applications. [First-boot details](docs/INSTALL.md#good-to-know-before-you-start)
6. Nothing to do for the boot resolution: RDNA4 Install (0.10.6 and later) sets OpenCore `UEFI -> Output -> Resolution` to `Max` where it was empty or below 2560 pixels wide. If the monitor does not show a picture at start with `Max`, set a resolution it supports, e.g. `3840x2160` or `2560x1440`; the installer leaves such a value alone. This is the OpenCore boot display setting; set the desktop resolution and refresh rate separately in macOS System Settings -> Displays.
7. In RDNA4 Control -> Overclocking, set **Busy boost** to **Smart** for normal use and leave **Minimum GPU Clock** at its lowest value (off). A lowest clock holds the GPU at a minimum frequency and raises idle power.

### Going back

When macOS starts, open **Applications -> RDNA4 -> RDNA4 Uninstall** to remove the driver and restore your original OpenCore configuration. If the desktop does not appear, choose **RDNA4: Remove the driver (restore the pre-install config)** in the OpenCore menu, or boot from your EFI backup. [Manual uninstall](installer/README-INSTALL.md#manual-uninstall)

<p align="right"><a href="#top">↑ Back to top</a></p>

<a id="features"></a>

## ⚡ Features and recorded validation

These results cover specific releases and hardware layouts; the [changelog](CHANGELOG.md) says what was tested in each release.

<p align="center"><img src="docs/images/metal.jpg" width="44%" alt="Metal"> <img src="docs/images/video.jpg" width="55%" alt="VCN"></p>

### ⚡ Metal · OpenGL · Vulkan

| Area | Recorded behavior |
|---|---|
| Desktop and Metal | WindowServer and applications use Metal |
| OpenGL | Runs through Apple's GL-on-Metal renderer; with 4,000 draws per frame 0.10.9 went from about 70 to 128 fps in our test program (RX 9070 XT) |
| Vulkan games | Games switched in **RDNA4 Vulkan Games** use RDNA4's own Vulkan driver; Euro Truck Simulator 2 at 2560×1440 ran at 110–120 fps (0.10.8, RX 9070 XT) and at 160 fps in the scene shown above (0.10.10) |
| Web graphics | WebGL, Safari WebGPU compute and PNG readback; see release notes for version-specific checks |

### 🎬 Hardware video

H.264/HEVC decode and encode, VP9 and AV1 paths; hardware availability depends on codec, resolution, application and release validation

### 🌈 Displays and HDR

| Area | Recorded behavior |
|---|---|
| Displays | A reference 4K DisplayPort monitor at 160 Hz with a second display at 165 Hz; EDID-based mode lists and layout-dependent HDMI modes |
| Hot-plug | Second-display plug, unplug and move tests, including video playback; main-display moves are opt-in |
| Scaled HiDPI | Scaled drawing modes on the reference 4K monitor |

### 🎛️ RDNA4 Control

| Area | Recorded behavior |
|---|---|
| Overclocking and profiles | Power limit, clocks, VRAM and a lower voltage inside the card's own limits; profiles that switch with the app (0.10.10, RX 9070 XT; not tested on an RX 9060 XT) |
| Fans | Automatic card curve, Quiet/Cool presets, fans always on and a custom five-point curve |
| Sensors | Accelerator statistics and optional VirtualSMC integration; RX 9060 XT telemetry has its own settings |

<img src="docs/images/rdna4-control-overclocking.png" alt="RDNA4 Control 1.18.5, Overclocking page: live readings, power limit in percent and watts, busy boost, clocks and voltage" width="860">

*The Overclocking page. The values are the developer's own for one card, not a recommendation.*


Settings for HDR, VRR, fans, video and sensors are documented in the settings guide. [Settings](docs/SETTINGS.md)

### 🎮 Gaming and benchmarks

*RX 9070 XT · Individual scenes, not averages*

| League of Legends | Rise of the Tomb Raider | Euro Truck Simulator 2 |
|:---:|:---:|:---:|
| [**196 FPS**](docs/images/lol-rx9070xt.jpg) | [**144 FPS**](docs/images/tomb-raider-rx9070xt.jpg) | [**160 FPS**](docs/images/ets2-rx9070xt.jpg) |

<details>
<summary>RX 9070 XT • Game screenshots and Geekbench Metal results</summary>

![OpenGL · RX 9070 XT · ~70 → 128 FPS](docs/images/opengl.svg)

![League of Legends on an RX 9070 XT under macOS Tahoe 26.7.3 (4K, 196 FPS)](docs/images/lol-rx9070xt.jpg)
*League of Legends on an RX 9070 XT, macOS Tahoe 26.7.3, 4K: 196 FPS (rc7m, Metal 285). This is a result from that build and setup.*

<table>
<tr>
<td width="50%"><img src="docs/images/tomb-raider-rx9070xt.jpg" alt="Rise of the Tomb Raider on an RX 9070 XT, 144 fps"></td>
<td width="50%"><img src="docs/images/ets2-rx9070xt.jpg" alt="Euro Truck Simulator 2 on an RX 9070 XT, 160 fps"></td>
</tr>
<tr>
<td>Rise of the Tomb Raider on an RX 9070 XT: 144 fps in this scene (kernel driver of 0.10.10)</td>
<td>Euro Truck Simulator 2 on an RX 9070 XT, 2560×1440: 160 fps in this scene (kernel driver of 0.10.10)</td>
</tr>
</table>

<img src="docs/images/geekbench7-rx9070xt.png" alt="Geekbench 7.1.2 Metal score 181335" width="420">

*Geekbench 7.1.2 Metal on an RX 9070 XT: 181,335, with a test build of 0.10.10*

</details>

<p align="right"><a href="#top">↑ Back to top</a></p>

<a id="boards"></a>

## 🔎 Cards it has run on

| Card | Board | Recorded use | Reported with |
|---|---|---|---|
| RX 9070 XT | PowerColor (PCI subsystem 148c:2435) | Developer's daily system; 4K 160 Hz + 1080p 165 Hz on DisplayPort; GPU checks of 0.10.0 and the OpenGL picture test of 0.10.9; Rise of the Tomb Raider and Euro Truck Simulator 2 with 0.10.10 | 0.1.9–0.10.10 |
| RX 9070 XT | XFX, including a Swift | User reports of desktop with Metal, 2560×1440 at 144 Hz and 2560×1080 at 200 Hz on DisplayPort. An HDMI monitor beside it stayed dark up to 0.10.8; 0.10.9 is meant to light it, not confirmed on this card yet | rc6c–rc6v, 0.10.8, issues [#2](https://github.com/ekremx25/9070XT-9060XT-Hackintosh-macOS/issues/2) and [#3](https://github.com/ekremx25/9070XT-9060XT-Hackintosh-macOS/issues/3) |
| RX 9060 XT | Sapphire PULSE (1da2:a493) | Tester reports of desktop/Metal, DisplayPort + HDMI, HDMI alone and hardware video; Geekbench Metal results 89,469 and 97,573; a 16 GB card with a 2560×1440 DP display reported fine on 0.1.9 | rc4r–rc6x, 0.1.9 |
| RX 9060 XT | Sapphire Nitro+ 16 GB | A user reported HDMI dark when DisplayPort was on, plus a 240 Hz ceiling on a 310 Hz monitor. HDMI second display and 120/240 Hz switching confirmed by tester with hdmi trials; 310 Hz was not confirmed | 0.1.9, issue [#15](https://github.com/ekremx25/9070XT-9060XT-Hackintosh-macOS/issues/15) |
| RX 9070 XT | Sapphire PURE 16 GB | Tester confirmed HDMI second display and 2560×1440 at 165 Hz on DisplayPort with a 1080p HDMI display connected (#27) | 0.10.2-hdmi7 |

<p align="right"><a href="#top">↑ Back to top</a></p>

<a id="docs"></a>

## 📚 Documentation

| [![Display and HDR settings](docs/images/dual-display.png)](docs/SETTINGS.md) | [![Driver components and build guide](docs/images/gpu-layers.png)](docs/BUILDING.md) |
|:---:|:---:|
| **[Display and HDR settings](docs/SETTINGS.md)** | **[Driver components and build guide](docs/BUILDING.md)** |

<em>Concept illustrations</em>

| Document | Read it when |
|---|---|
| [Install and first start](docs/INSTALL.md) | Before installing or updating |
| [Settings guide](docs/SETTINGS.md) | HDR, color, rotation, VRR, fans, Safari, AV1 and switches |
| [Known issues](docs/KNOWN_ISSUES.md) | Checking a fault or a layout limitation |
| [Changelog](CHANGELOG.md) | Looking up changes and older validation results |
| [Repository layout and building](docs/BUILDING.md) | Building or navigating the source |
| [Release verification](docs/RELEASE.md) | Checking packaged files against source |
| [Contributing](CONTRIBUTING.md) | Reporting a problem or submitting a change |
| [Security](SECURITY.md) | Understanding installation security changes |

<details>
<summary>Driver components</summary>

```mermaid
flowchart TD
    A[RDNA 4] --- B[Metal]
    A --- C[VideoToolbox]
    A --- D[Kernel]
    B --- E[Navi48Metal.bundle]
    C --- F[Navi48VADriver.bundle]
    C --- G[Navi48AV1Decoder.bundle]
    D --- H[Navi48Bringup.kext]
    D --- I[RDNA4FB.kext]
```

</details>

### 🗺️ [Roadmap](docs/ROADMAP.md) · [Brand guide](docs/BRAND.md)

<details>
<summary>Project posters</summary>

![RDNA 4](docs/images/rdna4-macos.jpg)

![Metal, 4K HiDPI, video acceleration, HDR, multiple displays and fan control. RX 9060 XT support is experimental.](docs/images/rdna4-features.jpg)

</details>

<p align="right"><a href="#top">↑ Back to top</a></p>

<a id="issues"></a>

## 🐞 Reporting a problem

Open an issue with your release, card model, macOS version, monitors and connections, and attach the zip from **RDNA4 Report**. [Issue form](https://github.com/ekremx25/9070XT-9060XT-Hackintosh-macOS/issues/new/choose) · [Contributing](CONTRIBUTING.md)

<p align="right"><a href="#top">↑ Back to top</a></p>

<a id="credits"></a>

## 🤝 Credits

<a href="https://github.com/ekremx25"><img src="https://github.com/ekremx25.png?size=96" width="44" alt="ekremx25"></a> <a href="https://github.com/Zephyr-Lyu"><img src="https://github.com/Zephyr-Lyu.png?size=96" width="44" alt="Zephyr-Lyu"></a> <a href="https://github.com/moka12579"><img src="https://github.com/moka12579.png?size=96" width="44" alt="moka12579"></a> <a href="https://github.com/poorlymac"><img src="https://github.com/poorlymac.png?size=96" width="44" alt="poorlymac"></a>

[All contributors](https://github.com/ekremx25/9070XT-9060XT-Hackintosh-macOS/graphs/contributors)

This work builds on the Navi48 / Cobalt64 bases, RDNA4FB (Sunneva N. Mariu), Mesa RADV, metal2vulkan (Anees Iqbal) with NullMoth Systems' changes, AMD's Linux amdgpu code and firmware, Lilu, OpenCore, AMFIAnchor (acidanthera, b00t0x), and rcodesign (Gregory Szorc).

The Overclocking page and the settings profiles follow [LACT](https://github.com/ilya-zlobintsev/LACT) (Ilya Zlobintsev, MIT) in idea and layout, and the menu bar panel was inspired by [RyzenStatus](https://github.com/DrogaBox/ryzenstatus-utils) (DrogaBox). No code of either is used.

AV1/VP9 parser and plug-in structure, and the YouTube userscript, use work from DrogaBox and Izzy's project. [vcn-video-decoders](https://github.com/wh0ami7/vcn-video-decoders) · [MIT notice](LICENSES/vcn-video-decoders-MIT-LICENSE.txt)

Thank you **Zephyr-Lyu** for #17–#23, #37 (the card rests at the desktop) and recovery dependencies, **moka12579** for #16, #36 (OpenGL) and the ETS2 and sensor work, and **poorlymac** for #38–#42 (X-Plane 12: found, lit and faster; Apple Photos; the start on a busy Mac). Special thanks to **Roigo** and **moka6483** for testing and help, and to everyone sending hardware reports.

<p align="right"><a href="#top">↑ Back to top</a></p>

<a id="license"></a>

## 📄 License

The project's own code uses the MIT License. Components from other projects retain their licences, including LGPL-3.0-or-later, BSD-3-Clause, MIT and AMD's firmware terms. The repository includes their notices and licence texts. [Project license](LICENSE) · [Third-party components](THIRD-PARTY.md) · [License texts](LICENSES/)

<p align="right"><a href="#top">↑ Back to top</a></p>

<a id="support"></a>

## ❤️ Support the project

I build and maintain my projects in my free time. To keep them going, I need your help. If this project is useful to you, even a small donation makes a real difference. Thank you for your support! 🙏

- **PayPal:** [$5](https://paypal.me/EdenEko/5USD) · [$10](https://paypal.me/EdenEko/10USD) · [$15](https://paypal.me/EdenEko/15USD) · [$20](https://paypal.me/EdenEko/20USD) · [any amount](https://paypal.me/EdenEko)
- **Bitcoin (BTC, SegWit):** `bc1q0kawe2uadjrdy5rskaytcqqj88zxksqj98rn4q`
- **Ethereum (ETH, ERC20):** `0xe0705bcb96bfa2e753a107723e35c068b439812f`
- **USDT (TRC20 / Tron):** `TNgv4mS487ehi96rg5TF5Lgij9fbtASXMM`
- **YouTube:** [LinuxLifeX](https://www.youtube.com/@LinuxLifeX)

Please use only the network shown for each address. Funds sent on another network can be lost.

<details>
<summary>⭐ Star History</summary>

[![Star History](https://api.star-history.com/svg?repos=ekremx25/9070XT-9060XT-Hackintosh-macOS&type=Date)](https://www.star-history.com/#ekremx25/9070XT-9060XT-Hackintosh-macOS&Date)

</details>

<p align="right"><a href="#top">↑ Back to top</a></p>
