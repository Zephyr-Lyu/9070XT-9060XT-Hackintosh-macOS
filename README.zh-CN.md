<a id="top"></a>

<div align="center">

[English](README.md) · [Türkçe](README.tr.md) · **中文**

<img src="docs/images/cover.jpg" width="100%" alt="AMD Radeon RDNA 4 · macOS Tahoe · OpenCore">

# <img src="docs/images/mark.svg" width="34" alt=""> macOS RDNA4 驱动

适用于通过 OpenCore 运行 macOS Tahoe 26 的开源显卡驱动，面向 AMD Radeon RX 9070、RX 9070 XT 和 RX 9060 XT。

**[下载](#downloads) &nbsp; · &nbsp; [安装或更新](#install) &nbsp; · &nbsp; [功能](#features) &nbsp; · &nbsp; [实测显卡](#boards) &nbsp; · &nbsp; [文档](#docs)**

[![最新版本](https://img.shields.io/github/v/release/ekremx25/9070XT-9060XT-Hackintosh-macOS?style=flat-square&color=ED1C24&label=release)](https://github.com/ekremx25/9070XT-9060XT-Hackintosh-macOS/releases/latest)
[![下载量](https://img.shields.io/github/downloads/ekremx25/9070XT-9060XT-Hackintosh-macOS/total?style=flat-square&color=007AFF)](https://github.com/ekremx25/9070XT-9060XT-Hackintosh-macOS/releases)
[![Stars](https://img.shields.io/github/stars/ekremx25/9070XT-9060XT-Hackintosh-macOS?style=flat-square&logo=github&color=8957E5)](https://github.com/ekremx25/9070XT-9060XT-Hackintosh-macOS/stargazers)
[![CI](https://img.shields.io/github/actions/workflow/status/ekremx25/9070XT-9060XT-Hackintosh-macOS/ci.yml?branch=main&style=flat-square&label=CI)](https://github.com/ekremx25/9070XT-9060XT-Hackintosh-macOS/actions/workflows/ci.yml)
[![许可证](https://img.shields.io/badge/license-MIT%20%2B%20third--party-blue?style=flat-square)](THIRD-PARTY.md)

</div>

<a id="downloads"></a>

## 📦 下载

**v1.0.1** · 桌面空闲时显卡能够休息、更可靠的唤醒、《古墓丽影：暗影》、X-Plane 12 与 Apple 照片。

| 文件 | 用途 |
|---|---|
| 📥 [RDNA4-macOS-1.0.1.dmg](https://github.com/ekremx25/9070XT-9060XT-Hackintosh-macOS/releases/download/v1.0.1/RDNA4-macOS-1.0.1.dmg) | **驱动程序**首次安装或更新 |
| 🔐 [SHA256SUMS-1.0.1.txt](https://github.com/ekremx25/9070XT-9060XT-Hackintosh-macOS/releases/download/v1.0.1/SHA256SUMS-1.0.1.txt) | 打开前校验驱动 DMG |
| 🎛️ [RDNA4-Control-1.18.5.dmg](https://github.com/ekremx25/9070XT-9060XT-Hackintosh-macOS/releases/download/v1.0.1/RDNA4-Control-1.18.5.dmg) | 可选 · GPU 监控与调节 |
| 🧩 [Adobe-AMD-Fix-1.2.dmg](https://github.com/ekremx25/9070XT-9060XT-Hackintosh-macOS/releases/download/v1.0.1/Adobe-AMD-Fix-1.2.dmg) | 可选 · Ryzen 系统上的 Adobe 应用 |

[版本说明与下载](https://github.com/ekremx25/9070XT-9060XT-Hackintosh-macOS/releases/tag/v1.0.1)

<details>
<summary>版本亮点与各型号显卡的更新</summary>

- **1.0.1 新增内容** — 桌面空闲时图形核心能够休息：一张 RX 9070 XT 的功耗从 108–122 W 降至 47–50 W（#37）。唤醒时先设置显示时钟，再点亮显示器；此前主 4K 显示器曾有一次保持黑屏。《古墓丽影：暗影》不再出现黑色斑块，X-Plane 12 可被识别且光照正确，Apple 照片使用显卡绘制，Mac 繁忙时启动检查更不容易失败。前两项目前仅在 RX 9070 XT 上运行过。[完整列表](CHANGELOG.md#101)
- **RDNA4 Control 的 Overclocking 页面** — 可设置显卡的功耗上限（百分比或瓦特）、最高 GPU 频率、最高显存频率（RX 9070 系列）以及更低的电压，并在同一页面查看频率、电压、功耗和温度。驱动不接受超出显卡自身限制的数值。功耗上限立即生效；电压、频率和显存在重启后生效。如果 Mac 死机或被强制关机，显卡下次启动时会使用出厂值。
- **随应用切换的配置文件** — 最多八个配置文件，各有自己的功耗上限、最高和最低 GPU 频率以及 busy boost。应用启动时配置文件生效，应用结束时恢复。主显示器使用 DisplayPort 且高于 60 Hz 时，播放视频期间也能切换，视频不会中断；在 60 Hz 下，切换可能要等视频结束。RDNA4 Control 必须保持运行。思路和布局来自 Linux 上的 [LACT](https://github.com/ilya-zlobintsev/LACT)，代码由本项目自行编写。
- **智能 busy boost** — 在 Off 和 Always 之外新增第三个选项：游戏和高负载程序让显卡保持最高频率，浏览器和视频则不会。更新会保留您的设置；请在 Overclocking 页面选择 Smart。现在无需重启。
- **Metal 性能** — 自 12 月 6 日的版本起，窗口绘制会让显卡在两段工作之间进入休息状态，Geekbench 7 因此损失约 5 %。现已修复。
- **浏览器中的 3D 页面（12 月 26 日修复，Metal 312）** — 带光照场景并使用一张阴影贴图的 WebGL 游戏此前显示为黑色，并拖慢整个桌面。已在同一版本号下修复：如果下载文件包含此修复，RDNA4 Install 会显示 Metal 312。
- **RDNA4 Control 1.18.5** — 全新窗口、可自选读数的菜单栏面板、Zero RPM 开关，除英语外还有土耳其语、日语和中文。风扇设置在重启后生效。
- **已知问题** — 只在一台 RX 9070 XT 上测试过（包括《古墓丽影：崛起》和 Euro Truck Simulator 2），没有在 RX 9060 XT 上测试。如果驱动找不到显卡的限制值，超频设置在该显卡上保持关闭。电压过低或频率过高会使 Mac 死机；我们的测试中，在 -60 mV 和提高显存频率时死机过一次。请小步调整。开启 HDR 时屏幕可能短暂变黑。
- **安装** — 请保留可启动的 EFI 备份。使用 `SHA256SUMS-1.0.1.txt` 校验下载文件，打开 `RDNA4-macOS-1.0.1.dmg`，运行 RDNA4 Install 后重启。如果 macOS 询问，请在重启前到“系统设置 > 隐私与安全性”中允许系统扩展。新页面需要 `RDNA4-Control-1.18.5.dmg`：把应用拖入“应用程序”文件夹并替换旧版本。可选工具 Adobe AMD Fix 1.2 保持不变。

**0.10.10 全部新内容见[更新日志](CHANGELOG.md#01010)。** 0.10.9（每次绘制工作量大幅减少的 OpenGL、XFX 显卡的 HDMI）和 0.10.8（流畅的窗口、单显示器硬件视频、更快的 Vulkan 游戏）带来的改进见[更新日志](CHANGELOG.md)。

</details>

<p align="right"><a href="#top">↑ 返回顶部</a></p>

<a id="gpu"></a>

## 🖥️ 概述

| 显卡 | 状态 |
|---|---|
| 🟢 **RX 9070 XT** (Navi 48) | 开发者已通过 DisplayPort 同时测试 4K 160 Hz 和 1080p 165 Hz。 |
| ⚪ **RX 9070** (Navi 48) | 下方测试记录来自 XT 型号，尚未列出 RX 9070 的独立结果。 |
| 🟠 **RX 9060 XT**（Navi 44） | **实验性支持** · 测试者在特定板卡上运行过桌面、Metal、硬件视频及 DP + HDMI。显示输出和刷新率限制取决于板卡 |

请根据显卡和显示器连接方式阅读当前版本说明与已知问题。[已知问题](docs/KNOWN_ISSUES.md)

<p align="right"><a href="#top">↑ 返回顶部</a></p>

<a id="requirements"></a>

## 📋 安装要求

- 使用 OpenCore 的 PC，安装 AMD Radeon RX 9070、RX 9070 XT 或 RX 9060 XT。
- macOS 26 Tahoe；已记录的测试系统使用 26.7.2 至 26.7.5。
- 约 2 GB 可用磁盘空间、管理员账户，以及 U 盘中的可用 EFI 备份。
- 使用 RDNA4 Install 安装或更新时，OpenCore 的 `Misc → Security → Vault` 必须设为 `Optional`。

> [!WARNING]
> AMFI 保持启用。首次安装时，安装程序会检查能否写入 `/Library/GPUBundles`，并不要求 `csr-active-config` 为某个固定值。[安装指南](installer/README-INSTALL.md)中的配置会降低 SIP 对内核扩展签名和文件系统的保护。无需仅为播放视频而修改 SIP 设置。 [安全说明](SECURITY.md)

macOS 27 移植版有独立的版本记录与安装步骤。[macOS 27 仓库](https://github.com/ekremx25/9070XT-Hackintosh-macOS27)

<p align="right"><a href="#top">↑ 返回顶部</a></p>

<a id="install"></a>

## 🛠️ 安装或更新

![校验 DMG、备份 EFI、安装并重启](docs/images/install-zh.svg)

安装程序修改 OpenCore 的 `config.plist`，保存备份并添加恢复启动菜单项。安装前请停用冲突的 RDNA4 驱动或 GPU 补丁。[安装指南](docs/INSTALL.md) · [手动安装](installer/README-INSTALL.md#manual-install-for-experts)

1. 从版本页面下载 DMG 和带版本号的校验文件，核对 DMG 的 SHA-256。
2. 阅读 DMG 中的 `READ FIRST.txt`，把 EFI 文件夹备份到 U 盘。
3. 打开 **RDNA4 Install**。如 macOS 阻止打开，请按安装指南操作。已有安装选择 **Update**。
4. 查看变更，在 macOS 自己的对话框中输入密码，然后重启。如系统要求允许 RDNA4FB，请在 **系统设置 -> 隐私与安全性** 中允许。
5. 首次启动后，等待约三分钟再打开应用。[首次启动说明](docs/INSTALL.md#good-to-know-before-you-start)

### 恢复或卸载

可以进入 macOS 时，打开 **Applications -> RDNA4 -> RDNA4 Uninstall** 卸载驱动并还原原始 OpenCore 配置。桌面无法出现时，在 OpenCore 菜单选择 **RDNA4: Remove the driver (restore the pre-install config)**，或从 EFI 备份启动。[手动卸载](installer/README-INSTALL.md#manual-uninstall)

<p align="right"><a href="#top">↑ 返回顶部</a></p>

<a id="features"></a>

## ⚡ 功能与验证记录

下列记录对应特定版本和硬件配置；各版本测试了哪些内容见[更新日志](CHANGELOG.md)。

<p align="center"><img src="docs/images/metal.jpg" width="44%" alt="Metal"> <img src="docs/images/video.jpg" width="55%" alt="VCN"></p>

### ⚡ Metal · OpenGL · Vulkan

| 项目 | 已记录的行为 |
|---|---|
| 桌面与 Metal | WindowServer 和应用使用 Metal |
| OpenGL | 通过 Apple 的 GL-on-Metal 渲染器运行；在每帧 4,000 次绘制的测试程序中，0.10.9 从约 70 fps 提高到 128 fps（RX 9070 XT） |
| Vulkan 游戏 | 在 **RDNA4 Vulkan Games** 中切换过的游戏使用 RDNA4 自带的 Vulkan 驱动；Euro Truck Simulator 2 在 2560×1440 下达到 110–120 fps（0.10.8，RX 9070 XT），在上图场景中为 160 fps（0.10.10） |
| 网页图形 | WebGL、Safari WebGPU 计算和 PNG 回读；各版本检查见版本说明 |

### 🎬 硬件视频加速

H.264/HEVC 解码与编码、VP9 和 AV1 路径；硬件可用性取决于编码格式、分辨率、应用与版本验证

### 🌈 显示器与 HDR

| 项目 | 已记录的行为 |
|---|---|
| 显示器 | 参考 4K DP 显示器 160 Hz，副屏 165 Hz；根据 EDID 列出模式，HDMI 模式取决于显示布局 |
| 热插拔 | 副屏插拔与换接口测试，包括视频播放时；主屏换接口需要选择启用 |
| 缩放 HiDPI | 参考 4K 显示器上的缩放绘制模式 |

### 🎛️ RDNA4 Control

| 项目 | 已记录的行为 |
|---|---|
| 超频与配置文件 | 在显卡自身限制内设置功耗上限、频率、显存和更低的电压；随应用切换的配置文件（0.10.10，RX 9070 XT；未在 RX 9060 XT 上测试） |
| 风扇 | 显卡自动曲线、Quiet/Cool 预设、常转及自定义五点曲线 |
| 传感器 | 加速器统计和可选 VirtualSMC 集成；RX 9060 XT 遥测有独立设置 |

<img src="docs/images/rdna4-control-overclocking.png" alt="RDNA4 Control 1.18.5 的 Overclocking 页面：实时读数、以百分比和瓦特表示的功耗上限、busy boost、频率和电压" width="860">

*Overclocking 页面。这些数值是开发者为自己的一块显卡设置的，并非推荐值。日常使用请将 **Busy boost** 设为 **Smart**，并把 **Minimum GPU Clock** 保持在最低值（关闭）。*


HDR、VRR、风扇、视频和传感器设置见指南。[设置指南](docs/SETTINGS.md)

### 🎮 游戏与性能测试

*RX 9070 XT · 单个场景的瞬时帧率*

| League of Legends | Rise of the Tomb Raider | Euro Truck Simulator 2 |
|:---:|:---:|:---:|
| [**196 FPS**](docs/images/lol-rx9070xt.jpg) | [**144 FPS**](docs/images/tomb-raider-rx9070xt.jpg) | [**160 FPS**](docs/images/ets2-rx9070xt.jpg) |

<details>
<summary>RX 9070 XT • 游戏截图与 Geekbench Metal 测试结果</summary>

![OpenGL · RX 9070 XT · ~70 → 128 FPS](docs/images/opengl.svg)

![RX 9070 XT 在 macOS Tahoe 26.7.3 上运行英雄联盟，4K，196 FPS](docs/images/lol-rx9070xt.jpg)
*RX 9070 XT，macOS Tahoe 26.7.3，4K，196 FPS（rc7m，Metal 285）。此结果对应当时的版本和硬件配置。*

<table>
<tr>
<td width="50%"><img src="docs/images/tomb-raider-rx9070xt.jpg" alt="RX 9070 XT 运行《古墓丽影：崛起》，144 fps"></td>
<td width="50%"><img src="docs/images/ets2-rx9070xt.jpg" alt="RX 9070 XT 运行 Euro Truck Simulator 2，160 fps"></td>
</tr>
<tr>
<td>RX 9070 XT 运行《古墓丽影：崛起》：此场景 144 fps（0.10.10 的内核驱动）</td>
<td>RX 9070 XT 运行 Euro Truck Simulator 2，2560×1440：此场景 160 fps（0.10.10 的内核驱动）</td>
</tr>
</table>

<img src="docs/images/geekbench7-rx9070xt.png" alt="Geekbench 7.1.2 Metal 得分 181335" width="420">

*RX 9070 XT，Geekbench 7.1.2 Metal：181,335；使用 0.10.10 的测试版本、降低的电压和 2650 MHz 显存（非出厂设置）。*

</details>

<p align="right"><a href="#top">↑ 返回顶部</a></p>

<a id="boards"></a>

## 🔎 运行过的板卡

| 显卡 | 板卡 | 使用记录 | 对应版本 |
|---|---|---|---|
| RX 9070 XT | PowerColor（PCI 子系统 148c:2435） | 开发者日常使用，DP 4K 160 Hz + 1080p 165 Hz；0.10.0 的 GPU 检查和 0.10.9 的 OpenGL 画面测试；0.10.10 运行《古墓丽影：崛起》和 Euro Truck Simulator 2 | 0.1.9–0.10.10 |
| RX 9070 XT | XFX，包括 Swift | 用户报告 Metal 桌面、DP 2560×1440 144 Hz 和 2560×1080 200 Hz。到 0.10.8 为止，同时连接的 HDMI 显示器不亮；0.10.9 应能点亮，但尚未在这款显卡上确认 | rc6c–rc6v、0.10.8，[#2](https://github.com/ekremx25/9070XT-9060XT-Hackintosh-macOS/issues/2)、[#3](https://github.com/ekremx25/9070XT-9060XT-Hackintosh-macOS/issues/3) |
| RX 9060 XT | Sapphire PULSE（1da2:a493） | 测试者报告桌面/Metal、DP + HDMI、仅 HDMI 与硬件视频；Geekbench Metal 89,469 和 97,573；16 GB 板卡配 DP 2560×1440 显示器报告 0.1.9 正常 | rc4r–rc6x、0.1.9 |
| RX 9060 XT | Sapphire Nitro+ 16 GB | 用户报告 DP 启用时 HDMI 黑屏，以及 310 Hz 显示器最高仅列出 240 Hz；测试者用 HDMI 试验版确认了 HDMI 副屏和 120/240 Hz 切换，310 Hz 未确认 | 0.1.9，[#15](https://github.com/ekremx25/9070XT-9060XT-Hackintosh-macOS/issues/15) |
| RX 9070 XT | Sapphire PURE 16 GB | 测试者确认 HDMI 副屏可用，并在连接 1080p HDMI 显示器时于 DP 上运行 2560×1440 165 Hz（#27） | 0.10.2-hdmi7 |

<p align="right"><a href="#top">↑ 返回顶部</a></p>

<a id="docs"></a>

## 📚 文档

| [![显示器与 HDR 设置](docs/images/dual-display.png)](docs/SETTINGS.md) | [![驱动组件与编译指南](docs/images/gpu-layers.png)](docs/BUILDING.md) |
|:---:|:---:|
| **[显示器与 HDR 设置](docs/SETTINGS.md)** | **[驱动组件与编译指南](docs/BUILDING.md)** |

<em>概念示意图</em>

| 文档 | 适用场景 |
|---|---|
| [安装与首次启动](docs/INSTALL.md) | 安装或更新之前 |
| [设置指南](docs/SETTINGS.md) | HDR、色彩、旋转、VRR、风扇、Safari、AV1 与各开关 |
| [已知问题](docs/KNOWN_ISSUES.md) | 排查故障或显示布局限制 |
| [更新日志](CHANGELOG.md) | 查看版本变化与以往验证记录 |
| [仓库结构与编译](docs/BUILDING.md) | 编译和浏览源码 |
| [安装包验证](docs/RELEASE.md) | 比较软件包与源码 |
| [贡献指南](CONTRIBUTING.md) | 报告问题或提交变更 |
| [安全说明](SECURITY.md) | 了解安装带来的安全变化 |

<details>
<summary>驱动组件</summary>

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

### 🗺️ [路线图](docs/ROADMAP.md) · [品牌指南](docs/BRAND.md)

<details>
<summary>项目海报</summary>

![RDNA 4](docs/images/rdna4-macos.jpg)

![Metal、4K HiDPI、视频加速、HDR、多显示器与风扇控制。RX 9060 XT 支持仍处于实验阶段。](docs/images/rdna4-features.jpg)

</details>

<p align="right"><a href="#top">↑ 返回顶部</a></p>

<a id="issues"></a>

## 🐞 报告问题

提交 issue 时写明驱动版本、板卡型号、macOS 版本、显示器和连接方式，并附上 **RDNA4 Report** 生成的 ZIP。[问题表单](https://github.com/ekremx25/9070XT-9060XT-Hackintosh-macOS/issues/new/choose) · [贡献指南](CONTRIBUTING.md)

<p align="right"><a href="#top">↑ 返回顶部</a></p>

<a id="credits"></a>

## 🤝 致谢

<a href="https://github.com/ekremx25"><img src="https://github.com/ekremx25.png?size=96" width="44" alt="ekremx25"></a> <a href="https://github.com/Zephyr-Lyu"><img src="https://github.com/Zephyr-Lyu.png?size=96" width="44" alt="Zephyr-Lyu"></a> <a href="https://github.com/moka12579"><img src="https://github.com/moka12579.png?size=96" width="44" alt="moka12579"></a> <a href="https://github.com/poorlymac"><img src="https://github.com/poorlymac.png?size=96" width="44" alt="poorlymac"></a>

[全部贡献者](https://github.com/ekremx25/9070XT-9060XT-Hackintosh-macOS/graphs/contributors)

本项目建立在 Navi48 / Cobalt64、RDNA4FB（Sunneva N. Mariu）、Mesa RADV、包含 NullMoth Systems 修改的 metal2vulkan（Anees Iqbal）、AMD Linux amdgpu 代码和固件、Lilu、OpenCore、AMFIAnchor（acidanthera、b00t0x）以及 rcodesign（Gregory Szorc）的工作之上。

Overclocking 页面和配置文件的思路与布局参照 [LACT](https://github.com/ilya-zlobintsev/LACT)（Ilya Zlobintsev，MIT），菜单栏面板受 [RyzenStatus](https://github.com/DrogaBox/ryzenstatus-utils)（DrogaBox）启发。两者的代码均未使用。

AV1/VP9 解析器、插件结构和 YouTube 用户脚本使用了 DrogaBox 与 Izzy 的工作。[vcn-video-decoders](https://github.com/wh0ami7/vcn-video-decoders) · [MIT 声明](LICENSES/vcn-video-decoders-MIT-LICENSE.txt)

感谢 **Zephyr-Lyu** 的 #17–#23、#37（桌面空闲时显卡能够休息）与恢复依赖，**moka12579** 的 #16、#36（OpenGL）以及 ETS2 和传感器方面的工作，以及 **poorlymac** 的 #38–#42（X-Plane 12、Apple 照片以及繁忙时的启动检查）。特别感谢 **Roigo** 和 **moka6483** 的测试与帮助，以及所有提交硬件报告的用户。

<p align="right"><a href="#top">↑ 返回顶部</a></p>

<a id="license"></a>

## 📄 许可证

项目自有代码使用 MIT 许可证。第三方组件保留各自的许可证，包括 LGPL-3.0-or-later、BSD-3-Clause、MIT 和 AMD 固件条款。相关声明和许可证全文保存在仓库中。[项目许可证](LICENSE) · [第三方组件](THIRD-PARTY.md) · [许可证全文](LICENSES/)

<p align="right"><a href="#top">↑ 返回顶部</a></p>

<a id="support"></a>

## ❤️ 支持项目

我利用业余时间开发和维护这些项目。要让它们继续下去，我需要大家的帮助。如果本项目对你有用，哪怕是一笔小额捐赠也会带来很大的帮助。感谢你的支持！🙏

- **PayPal:** [$5](https://paypal.me/EdenEko/5USD) · [$10](https://paypal.me/EdenEko/10USD) · [$15](https://paypal.me/EdenEko/15USD) · [$20](https://paypal.me/EdenEko/20USD) · [自定义金额](https://paypal.me/EdenEko)
- **Bitcoin (BTC, SegWit):** `bc1q0kawe2uadjrdy5rskaytcqqj88zxksqj98rn4q`
- **Ethereum (ETH, ERC20):** `0xe0705bcb96bfa2e753a107723e35c068b439812f`
- **USDT (TRC20 / Tron):** `TNgv4mS487ehi96rg5TF5Lgij9fbtASXMM`
- **YouTube:** [LinuxLifeX](https://www.youtube.com/@LinuxLifeX)

请仅使用各地址标明的网络。通过其他网络转账可能导致资金丢失。

<details>
<summary>⭐ Star History</summary>

[![Star History](https://api.star-history.com/svg?repos=ekremx25/9070XT-9060XT-Hackintosh-macOS&type=Date)](https://www.star-history.com/#ekremx25/9070XT-9060XT-Hackintosh-macOS&Date)

</details>

<p align="right"><a href="#top">↑ 返回顶部</a></p>
