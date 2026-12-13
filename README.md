> ### Support
> **If this project helps you, a small donation would mean a lot: I'd like to buy a plane ticket to spend New Year's with my family. Thank you! 🙂**
>
> **PayPal:** [☕ $5](https://paypal.me/EdenEko/5USD) · [$10](https://paypal.me/EdenEko/10USD) · [$15](https://paypal.me/EdenEko/15USD) · [$20](https://paypal.me/EdenEko/20USD) · [any amount](https://paypal.me/EdenEko)
>
> **USDT (TRC20 / Tron): `TNgv4mS487ehi96rg5TF5Lgij9fbtASXMM`**
>
> **Send USDT on the TRC20 (Tron) network only; funds sent on another network can be lost.**
>
> **YouTube:** my channel, [LinuxLifeX](https://www.youtube.com/@LinuxLifeX) · **Türkçe:** YouTube kanalım: [LinuxLifeX](https://www.youtube.com/@LinuxLifeX)

# RDNA4 driver for macOS (AMD Radeon RX 9070 / 9070 XT / RX 9060 XT)

An open driver stack that runs the macOS 26 (Tahoe) desktop on an AMD RDNA4 graphics card in an OpenCore PC:
kernel driver, display, Metal, video decode and encode, with a one-click installer.

**Start here:** [Does my card work?](#cards-it-has-run-on) · [Install](#install) · [Going back / uninstall](#install) ·
[Known issues](docs/KNOWN_ISSUES.md) · [What the install changes in macOS security](SECURITY.md)

> **Download:** the installer DMG is on the [Releases](../../releases/latest) page (`RDNA4-macOS-0.1.10.dmg`).
> **macOS 27.2 (Golden Gate, NullMoth Liberator):** the driver for the RX 9070 / 9070 XT on macOS 27 (package 0.1.4, built from this repo's 0.1.3 source) is in its own repo: [9070XT-Hackintosh-macOS27](https://github.com/ekremx25/9070XT-Hackintosh-macOS27) (one-click installer run from macOS 26; Liberator updates need no manual steps).
>
> It installs on an **RX 9070 / RX 9070 XT** (proven on the developer's machine) and on an **RX 9060 XT** (experimental: desktop, Metal and two monitors work on a tester's card; open issues: [Known issues](docs/KNOWN_ISSUES.md)). Read `READ FIRST.txt` in the DMG before you install, and **back up your EFI folder to a USB stick first**: the installer edits your OpenCore `config.plist` (it keeps a backup and adds a boot-menu entry that restores it).
>
> **Türkçe:** RX 9070 / 9070 XT ve RX 9060 XT için macOS (Hackintosh) sürücüsü. Kurulum DMG'si [Releases](../../releases/latest) sayfasında. Kurmadan önce EFI klasörünüzü bir USB belleğe yedekleyin ve DMG'deki `READ FIRST.txt` dosyasını okuyun. **macOS 27.2 (Golden Gate):** RX 9070 / 9070 XT için sürücü (paket 0.1.4, bu deponun 0.1.3 kaynağından) ayrı depoda: [9070XT-Hackintosh-macOS27](https://github.com/ekremx25/9070XT-Hackintosh-macOS27). RX 9070 XT'de kanıtlandı; RX 9060 XT deneysel (masaüstü, Metal ve iki monitör çalışıyor). Kendi sorumluluğunuzdadır.
> Kurulum ve ilk açılış: [docs/INSTALL.md](docs/INSTALL.md) · Ayarlar (HDR, 10 bit, fanlar): [docs/SETTINGS.md](docs/SETTINGS.md) · Bilinen sorunlar: [docs/KNOWN_ISSUES.md](docs/KNOWN_ISSUES.md) · Sürüm notları: [CHANGELOG.md](CHANGELOG.md)
>
> **中文：** 安装与首次启动见 [docs/INSTALL.md](docs/INSTALL.md)；HDR、10 位桌面、色彩、旋转、风扇及各开关的设置方法见 [docs/SETTINGS.md](docs/SETTINGS.md)（含中文）。

![League of Legends on an RX 9070 XT under macOS Tahoe 26.7.3 (4K, 196 FPS)](docs/images/lol-rx9070xt.jpg)
*League of Legends on an RX 9070 XT, macOS Tahoe 26.7.3, 4K: 196 FPS (rc7m, Metal 285).*

## New in 0.1.10 (12 December 2026)

Kernel 0.1.171, Metal 294 and the video decoder 0.5.13 changed; everything else is the file of 0.1.9. Full notes:
[Changelog](CHANGELOG.md).

- **DaVinci Resolve 21:** effects that showed a green / blue garbage frame are drawn right (a 16-bit byte swap the shader
  translator did not know).
- **Hardware HEVC decode up to 8K** (8192 x 4352, 8 and 10 bit): 5K, 6K and 8K clips no longer fall to the CPU.
- **More than four videos at once stay fast:** every one of the 8 video sessions now has its fast picture path (the fifth and later
  ones read each picture out of video memory, about 1 s for 4K 10-bit, and an editor could freeze).
- **Known limit:** Resolve opens one decoder per timeline clip; past 8 the CPU decodes, and a 5K / 8K clip there can stutter.
- **Updating:** RDNA4 Install -> Update, restart once. Trouble with 0.1.10? The release page also has `RDNA4-macOS-0.1.9-bswap.dmg`:
  0.1.9 with only the DaVinci Resolve fix (Metal 294), the kernel driver and video decoder of 0.1.9; its Update switches to it.
- Run on the test Mac (RX 9070 XT 16 GB, 32 GB RAM, AMD B840 board, a 4K monitor at 160 Hz and a 1080p monitor at 165 Hz on DisplayPort) with exactly these files: a start-up with no new fault in the driver's log; hardware H.264 and HEVC encode and decode (3 x 2 x 120 frames, every frame right); hardware HEVC 10-bit decode of a 3840x1620, a 5120x2160 and a 7652x4304 clip, 60 frames each, every frame the same as the software decoder's (7652x4304: 26.8 frames per second); DaVinci Resolve 21 playback of a project with these clips. Not run: the package's own Update with the final package, sleep and wake, an RX 9060 XT.

> **Türkçe - 0.1.10'da yeni:** kernel sürücüsü (0.1.171), Metal (294) ve video çözücü (0.5.13) değişti. (1) **DaVinci Resolve 21:**
> yeşil / mavi bozuk kare gösteren efektler doğru çiziliyor (gölgelendirici çevirmeninin bilmediği 16 bitlik bayt değişimi).
> (2) **8K'ya kadar donanımla HEVC çözme** (8192 x 4352, 8 ve 10 bit): 5K, 6K ve 8K klipler artık işlemciye düşmüyor. (3) **Aynı anda
> dörtten fazla video hızlı:** 8 video oturumunun hepsi hızlı yolu kullanıyor (beşinci ve sonrakiler her kareyi ekran kartı
> belleğinden okuyordu, 4K 10 bitte kare başına yaklaşık 1 saniye; kurgu programları donabiliyordu). Bilinen sınır: Resolve zaman
> çizelgesindeki her klip için bir çözücü açıyor; 8'in üstündekileri işlemci çözüyor, oradaki bir 5K / 8K klip takılabilir.
> Güncelleme: RDNA4 Install -> Update, bir kez yeniden başlatın. Test Mac'inde çalıştırıldı: yeni hata satırı olmayan açılış,
> donanımla H.264 / HEVC kodlama ve çözme (her kare doğru), 4K, 5K ve 7652x4304 HEVC 10 bit kliplerin donanımla çözülmesi (her kare
> işlemcinin çözdüğüyle aynı; 8K'da saniyede 26,8 kare), Resolve'da oynatma. Denenmedi: son paketle Update, uyku, RX 9060 XT.
>
> **中文 - 0.1.10 新增：** 内核驱动（0.1.171）、Metal（294）和视频解码器（0.5.13）有变化。（1）**DaVinci Resolve 21：** 原来显示绿色 /
> 蓝色花屏的特效现在正确绘制（着色器转换器不认识的 16 位字节交换）。（2）**硬件 HEVC 解码最高 8K**（8192 x 4352，8 位和 10 位）：
> 5K、6K、8K 片段不再交给 CPU。（3）**同时超过四个视频也保持流畅：** 8 个视频会话都使用快速路径（第五个及以后的会话以前要从显存读取每一帧，
> 4K 10 位每帧约 1 秒，剪辑软件可能卡住）。已知限制：Resolve 为时间线上的每个片段打开一个解码器；超过 8 个时由 CPU 解码，其中的
> 5K / 8K 片段可能卡顿。更新：RDNA4 Install -> Update，重启一次。已在测试 Mac 上运行：启动无新错误、硬件 H.264 / HEVC 编解码（每帧正确）、
> 4K、5K 和 7652x4304 HEVC 10 位片段硬件解码（每帧与软件解码相同；8K 每秒 26.8 帧）、Resolve 播放。未运行：用最终安装包 Update、睡眠、RX 9060 XT。

## New in 0.1.9 (12 December 2026)

The kernel driver (0.1.169) and RDNA4FB (0.0.64) changed, pull request #13 by [Zephyr-Lyu](https://github.com/Zephyr-Lyu);
everything else is the file of 0.1.8. Full notes: [Changelog](CHANGELOG.md).

- **Clean power off and restart:** each DisplayPort stream is blanked at a frame boundary and its link turned off before the card
  shuts down (4K DSC / HDR monitors showed two flashes of garbage). `navi48-offblank=0` = off.
- **USB at Shut Down on every board:** every USB 3 controller (AMD, Intel, add-in cards) is stopped with its wake signal off at
  power off, for boards that power straight back on. A USB keyboard can then no longer switch the PC on. `navi48-usbquiesce=0` = off.
- **Display sleep** blanks the output the main monitor is on, also at 120 Hz and more.
- **Video engine** recovers after a failed job instead of staying off until the next restart; small sleep fixes.
- **Updating:** RDNA4 Install -> Update, restart once. RDNA4FB changed: macOS may ask you to allow it again (Privacy & Security).
- Run on the test Mac (RX 9070 XT 16 GB, 32 GB RAM, AMD B840 board, a 4K monitor at 160 Hz and a 1080p monitor at 165 Hz on DisplayPort, `navi48-s3=2`) with the trial package holding these files, installed by Update: a restart, start-ups with no new fault in the driver's log, hardware H.264 and HEVC encode and decode (3 x 2 x 120 frames, every frame right), WebGL 2 right, one sleep and wake (the card back after 11 s; the display was blanked on the right output going in), one Shut Down and a new start with no new fault. The author ran a 4K 170 Hz HDR DSC monitor and an Intel Z890 board. Not run: a 4K DSC / HDR monitor and an Intel board on the test Mac, the video recovery path, an RX 9060 XT.

> **Türkçe - 0.1.9'da yeni:** kernel sürücüsü (0.1.169) ve RDNA4FB (0.0.64) değişti, Zephyr-Lyu'nun #13 çekme isteği. (1) **Temiz
> kapanma ve yeniden başlatma:** kart kapanmadan önce her DisplayPort görüntüsü bir kare sınırında karartılıyor ve bağlantı
> kapatılıyor (4K DSC / HDR monitörlerde iki kısa bozuk görüntü vardı); `navi48-offblank=0` = kapalı. (2) **Her anakartta
> kapatmada USB:** tüm USB 3 denetleyicileri (AMD, Intel, ek kartlar) kapatmada durduruluyor ve uyandırma sinyalleri kapatılıyor;
> kapattıktan sonra kendiliğinden açılan kartlar için. USB klavye bilgisayarı artık açamaz. `navi48-usbquiesce=0` = kapalı.
> (3) **Ekran uykusu** ana monitörün bağlı olduğu çıkışı karartıyor, 120 Hz ve üstünde de. (4) **Video motoru** bir hatadan sonra
> yeniden başlatmaya kadar kapalı kalmak yerine toparlanıyor; küçük uyku düzeltmeleri. Güncelleme: RDNA4 Install -> Update, bir
> kez yeniden başlatın; RDNA4FB değiştiği için macOS yeniden izin isteyebilir (Gizlilik ve Güvenlik). Test Mac'inde (RX 9070 XT,
> AMD B840, DisplayPort'ta 4K 160 Hz + 1080p 165 Hz) çalıştırıldı: yeniden başlatma, yeni hata satırı olmayan açılışlar, donanımla
> H.264 / HEVC kodlama ve çözme (her kare doğru), WebGL 2, bir uyku ve uyanma (kart 11 saniyede geri geldi), bir Kapat ve yeni hata
> olmadan yeniden açılış. Denenmedi: test Mac'inde 4K DSC / HDR monitör ve Intel anakart, video kurtarma
> yolu, RX 9060 XT.
>
> **中文 - 0.1.9 新增：** 内核驱动（0.1.169）和 RDNA4FB（0.0.64）有变化，Zephyr-Lyu 的 #13。（1）**干净的关机和重启：**
> 显卡关闭前，每个 DisplayPort 画面在帧边界处消隐并关闭链路（4K DSC / HDR 显示器以前会闪两下花屏）；`navi48-offblank=0` = 关闭。
> （2）**所有主板关机时停止 USB：** 关机时停止所有 USB 3 控制器（AMD、Intel、扩展卡）并关闭唤醒信号，解决关机后自动开机的主板；
> 之后 USB 键盘不能再开机。`navi48-usbquiesce=0` = 关闭。（3）**显示器睡眠** 会消隐主显示器所在的输出口，120 Hz 及以上也可以。
> （4）**视频引擎** 出错后会恢复，而不是一直关闭到重启；睡眠的小修复。更新方法：RDNA4 Install -> Update，重启一次；RDNA4FB 有变化，
> macOS 可能会再次要求允许（隐私与安全性）。已在测试 Mac（RX 9070 XT，AMD B840，DisplayPort 4K 160 Hz + 1080p 165 Hz）上运行：
> 重启、启动无新错误、硬件 H.264 / HEVC 编码和解码（每一帧都正确）、WebGL 2、一次睡眠唤醒（显卡 11 秒后恢复）、一次关机和重新开机
> （没有新错误）。未运行：测试 Mac 上的 4K DSC / HDR 显示器和 Intel 主板、视频恢复路径、RX 9060 XT。

## New in 0.1.8 (12 December 2026)

The kernel driver (0.1.168) and the Metal driver (293) changed; everything else is the file of 0.1.7. Full notes:
[Changelog](CHANGELOG.md).

- **Applications share card memory more fairly.** One application could take all the card memory applications may take, and the
  next one found none. The last 1/64 (241 MB on a 16 GB card) now stays for applications that hold less; the largest one is told
  that much less (about 13.0 GB on a 16 GB card, 13.2 GB in 0.1.7). Boot-arg `navi48-appkeep=<MiB>`, `0` = off.
- **System memory follows the RAM.** What the card borrows from system memory is now 3/16 (one application) and 5/16 (all) of
  the RAM, never more than before; no change with 32 GB or more. Boot-arg `navi48-sysscale=0` = the old numbers.
- **Switch files must be root's.** `n48m-off` and the test switches in `/private/tmp` count only when made with `sudo`; shader
  details for ray tracing, function tables and Metal 4 are checked more strictly.
- **Optional sleep with the 4K DSC mode** (`navi48-dp4k`), by [Zephyr-Lyu](https://github.com/Zephyr-Lyu) (#11):
  `sudo nvram navi48-s3dp4k=1`, restart. Off by default; **not run on the project's test Mac**. For everybody who sleeps, HDR
  and variable refresh go off for a moment before the sleep and come back after the wake.
- **The Metal driver reuses what it builds for each drawing pass** (#12, Zephyr-Lyu). If drawing goes wrong:
  `sudo touch /private/tmp/n48m-nofbcache`, reopen the application, and report it.
- **OpenGL applications no longer crash when they copy a frame** (Metal 293; Dubler2 crashed at launch). The download was
  replaced with this fix on 12 Dec 2026; if you installed 0.1.8 earlier, download it again and Update.
- **Updating:** RDNA4 Install -> Update, restart once (RDNA4FB is unchanged: no new Allow).
- Run on one RX 9070 XT, 32 GB RAM (4K at 160 Hz + 1080p at 165 Hz, `navi48-s3=2`) with the trial package holding these files:
  start-ups with no new fault; a test program asking for 15 GB stopped with the kept part free; a non-root `n48m-off` ignored;
  one sleep and wake (the card back after 11 s); a Metal 4 test program, 5000 layered and 5000 attachment-reading passes, every
  pixel right; an hour of ordinary use with Photoshop, Premiere Pro and a browser (WebGL 1 and 2 drew right): no new fault line, no panic, no frame refused. Not run: this package's own Update, the 4K DSC sleep switch, a dark wake, a 3D game, a Mac with less
  than 32 GB, an RX 9060 XT.

> **Türkçe - 0.1.8'de yeni:** kernel sürücüsü (0.1.168) ve Metal sürücüsü (293) değişti. (1) **Uygulamalar kart belleğini daha
> adil paylaşıyor:** son 1/64 (16 GB kartta 241 MB) az bellek kullanan uygulamalara kalıyor; en büyük uygulamaya o kadar az
> bildiriliyor (16 GB kartta yaklaşık 13,0 GB). `navi48-appkeep=<MiB>`, `0` = kapalı. (2) **Sistem belleği RAM'e göre:** tek
> uygulama RAM'in 3/16'sı, hepsi 5/16'sı, hiçbir zaman eskisinden fazla değil; 32 GB ve üstünde değişiklik yok.
> `navi48-sysscale=0` = eski sayılar. (3) **Anahtar dosyaları root'un olmalı:** `/private/tmp` içindeki `n48m-off` ve deneme
> anahtarları yalnızca `sudo` ile yapılınca sayılıyor; ışın izleme, fonksiyon tabloları ve Metal 4 shader bilgileri daha sıkı
> denetleniyor. (4) **4K DSC modunda isteğe bağlı uyku** (#11, Zephyr-Lyu): `sudo nvram navi48-s3dp4k=1`, yeniden başlatın;
> varsayılan kapalı, test Mac'inde denenmedi. Uykudan hemen önce HDR ve değişken yenileme bir an kapanır, uyanınca geri gelir.
> (5) **Metal her çizimde yaptığını yeniden kullanıyor** (#12, Zephyr-Lyu); çizim bozulursa
> `sudo touch /private/tmp/n48m-nofbcache`, uygulamayı yeniden açın ve bildirin. (6) **OpenGL uygulamaları bir kareyi
> kopyalarken artık çökmüyor** (Metal 293; Dubler2 açılışta çöküyordu). İndirme 12 Aralık'ta bu düzeltmeyle değiştirildi;
> 0.1.8'i daha önce kurduysanız yeniden indirip Update yapın. Güncelleme: RDNA4 Install -> Update, bir kez
> yeniden başlatın (RDNA4FB aynı, yeni izin yok). Bir RX 9070 XT'de (32 GB RAM) deneme paketiyle çalıştırıldı: açılışlarda yeni
> hata yok; 15 GB isteyen deneme programı korunan pay boşken durduruldu; `sudo`suz `n48m-off` yok sayıldı; bir uyku-uyanma
> (kart 11 saniyede geri geldi); Metal 4 deneme programı 5000'er çizimde her pikseli doğru çizdi; Photoshop, Premiere Pro ve tarayıcıyla bir saatlik normal kullanım (WebGL 1 ve 2 doğru çizdi): yeni hata satırı yok, çökme yok, reddedilen kare yok. Çalıştırılmayanlar:
> bu paketin kendi Update'i, 4K DSC uyku anahtarı, yarı uyanma, 3D oyun, 32 GB'tan az RAM, RX 9060 XT.
>
> **中文 - 0.1.8 新增：** 内核驱动（0.1.168）和 Metal 驱动（293）有变化。（1）**应用之间更公平地分配显存：** 最后 1/64（16 GB
> 显卡上为 241 MB）留给占用较少的应用；最大的应用看到的显存相应减少（16 GB 显卡约 13.0 GB）。`navi48-appkeep=<MiB>`，`0` = 关闭。
> （2）**系统内存随内存大小调整：** 单个应用为内存的 3/16，全部为 5/16，不会超过以前；32 GB 及以上没有变化。`navi48-sysscale=0` = 旧数值。
> （3）**开关文件必须由 root 创建：** `/private/tmp` 中的 `n48m-off` 和测试开关只有用 `sudo` 创建时才生效；更严格地检查光线追踪、函数表和
> Metal 4 的着色器信息。（4）**4K DSC 模式下可选的睡眠**（#11，Zephyr-Lyu）：`sudo nvram navi48-s3dp4k=1`，然后重启；默认关闭，未在测试
> Mac 上运行。睡眠前 HDR 和可变刷新率会短暂关闭，唤醒后恢复。（5）**Metal 复用每次绘制所建的对象**（#12，Zephyr-Lyu）；如果绘制出错：
> `sudo touch /private/tmp/n48m-nofbcache`，重新打开应用并报告。（6）**OpenGL 应用复制画面时不再崩溃**（Metal 293；Dubler2
> 启动时会崩溃）。下载文件已于 12 月 12 日替换为包含此修复的版本；如果之前安装过 0.1.8，请重新下载并 Update。更新方法：RDNA4 Install -> Update，重启一次（RDNA4FB 未变，无需再次允许）。
> 已在一块 RX 9070 XT（32 GB 内存）上用试用包运行：启动时没有新错误；请求 15 GB 的测试程序在保留部分仍空闲时被停止；未用 `sudo` 创建的
> `n48m-off` 被忽略；一次睡眠唤醒（显卡 11 秒后恢复）；Metal 4 测试程序各 5000 次绘制，每个像素都正确；使用 Photoshop、Premiere Pro 和浏览器正常使用一小时（WebGL 1 和 2 绘制正确）：没有新的错误记录，没有崩溃，没有被拒绝的帧。未运行：本安装包自身的 Update、
> 4K DSC 睡眠开关、暗唤醒、3D 游戏、少于 32 GB 内存的 Mac、RX 9060 XT。

## New in 0.1.7 (11 December 2026)

A security release: nothing is faster, the driver is harder to misuse by another program on the same Mac. The kernel driver
(0.1.166), RDNA4FB (0.0.63), the Metal driver (290), the application service and the installer changed. Full notes:
[Changelog](CHANGELOG.md); what each point does and does not protect against: [SECURITY.md](SECURITY.md).

- **Applications are admitted for what they are, not for their name.** The list of applications that may use the card was a list
  of names, so a program built under the name "Chess" was let in. A listed name is now admitted only for a system program with
  that file name, a program signed by the team of an installed application, or a program running from an installed application's
  folder. **If an application stops drawing with the card after the update**, pin its place:
  `sudo /usr/local/navi48/python/bin/python3 -I -B /usr/local/navi48/apps/apps2.py --allow "/path/to/App.app"`
  (off: `--ident off`, or the boot-arg `navi48-appident=0`).
- **Card memory is kept for WindowServer.** An application could fill the card's memory and stop the desktop until a restart.
  Applications now leave WindowServer a floor (about 1.9 GB on a 16 GB card); what they ask for past it continues in system
  memory. **An application is therefore told less card memory than before**: on a 16 GB card DaVinci Resolve shows 13.2 GB
  (15.9 GB before). Boot-arg `navi48-wsreserve=<MiB>` sets the floor, `0` switches the rule off.
- **Windows of different applications are walled off on the card**, and smaller holes are closed: planted files in
  `/private/tmp` and `/private/var/tmp`, broken shader files, EFI partitions the installer left mounted, an install that stopped
  half way, Uninstall. **Adobe AMD Fix is 1.2** (its root service no longer follows links); if you use it, install it over 1.1.
- **Updating:** RDNA4 Install -> Update, restart once. macOS asks once more to allow RDNA4FB: allow it before the restart.
- Run on one RX 9070 XT (4K at 160 Hz + 1080p at 165 Hz) with trial packages holding these files: three start-ups with kernel
  0.1.166 and no fault in the driver's log; every running application admitted; a program built as "Chess" refused; a test
  application asking for 15 GB left WindowServer untouched; one sleep and wake; a 4K VP9 video decoded by the card with Photoshop
  open. The trial found a fault in 0.1.165's memory rule (a video session refused and decoded in software); 0.1.166 fixes it, and
  the case that triggers it was checked by the host test, not again on the card. Not run: this package's own Update, a 3D game,
  a long session, the off switches, an Uninstall, an RX 9060 XT (on a card with a 256 MiB memory window a 4K video may fall back
  to software decoding sooner than before).

> **Türkçe - 0.1.7'de yeni:** bir güvenlik sürümü; hız aynı, sürücü aynı Mac'teki başka bir programın kötüye kullanmasına karşı
> daha dayanıklı. Kernel sürücüsü (0.1.166), RDNA4FB (0.0.63), Metal sürücüsü (290), uygulama servisi ve kurucu değişti.
> (1) **Uygulamalar adıyla değil, ne olduklarıyla kabul ediliyor:** kartı kullanabilen uygulamaların listesi bir isim listesiydi;
> "Chess" adıyla derlenen bir program içeri alınıyordu. Artık listedeki bir isim yalnızca o dosya adını taşıyan bir sistem
> programı, kurulu bir uygulamanın geliştirici ekibince imzalanmış bir program ya da kurulu bir uygulamanın klasöründen çalışan
> bir program için kabul ediliyor. **Güncellemeden sonra bir uygulama kartla çizmeyi bırakırsa** yerini ekleyin:
> `sudo /usr/local/navi48/python/bin/python3 -I -B /usr/local/navi48/apps/apps2.py --allow "/yol/Uygulama.app"` (kapatmak için
> `--ident off` ya da `navi48-appident=0` açılış argümanı). (2) **Kart belleğinin bir kısmı WindowServer'a ayrılıyor:** bir
> uygulama kartın belleğini doldurup masaüstünü yeniden başlatana kadar durdurabiliyordu. Uygulamalar artık WindowServer'a bir
> pay bırakıyor (16 GB kartta yaklaşık 1,9 GB); bunun üstündeki istekler sistem belleğinde sürüyor. **Bu yüzden uygulamalara
> eskisinden az kart belleği bildiriliyor:** 16 GB kartta DaVinci Resolve 13,2 GB gösteriyor (önce 15,9 GB).
> `navi48-wsreserve=<MiB>` payı ayarlar, `0` kuralı kapatır. (3) **Farklı uygulamaların pencereleri kartta birbirinden
> ayrıldı** ve küçük açıklar kapatıldı (`/private/tmp` ve `/private/var/tmp` içine bırakılan dosyalar, bozuk shader dosyaları,
> kurucunun bağlı bıraktığı EFI bölümleri, yarıda kalan kurulum, Uninstall). **Adobe AMD Fix artık 1.2**; kullanıyorsanız 1.1'in
> üzerine kurun. Güncelleme: RDNA4 Install -> Update, bir kez yeniden başlatın; macOS RDNA4FB için bir kez daha izin ister,
> yeniden başlatmadan önce izin verin. Bir RX 9070 XT'de (160 Hz'de 4K + 165 Hz'de 1080p), bu dosyaları taşıyan deneme
> paketleriyle çalıştırıldı: kernel 0.1.166 ile üç açılış, sürücü kaydında hata yok; çalışan her uygulama kabul edildi; "Chess"
> adıyla derlenen bir program reddedildi; 15 GB isteyen bir deneme uygulaması WindowServer'ı etkilemedi; bir uyku ve uyanma;
> Photoshop açıkken kartın çözdüğü bir 4K VP9 video. Deneme, 0.1.165'in bellek kuralında bir hata buldu (bir video oturumu
> reddedildi ve yazılımla çözüldü); 0.1.166 bunu düzeltiyor, hatayı tetikleyen durum kartta değil yerel testle doğrulandı.
> Çalıştırılmayanlar: bu paketin kendi Update'i, bir 3D oyun, uzun bir oturum, kapatma anahtarları, Uninstall, RX 9060 XT
> (256 MiB bellek pencereli bir kartta 4K video eskisinden erken yazılımla çözülebilir). Ayrıntılar:
> [CHANGELOG.md](CHANGELOG.md), [SECURITY.md](SECURITY.md).
>
> **中文 - 0.1.7 新增：** 这是一个安全版本：速度没有变化，但驱动更难被同一台 Mac 上的其他程序滥用。内核驱动（0.1.166）、RDNA4FB（0.0.63）、Metal
> 驱动（290）、应用服务和安装程序有变化。（1）**按程序的真实身份而不是名称放行：** 以前允许使用显卡的应用列表只是名称列表，一个以“Chess”命名编译的程序
> 也会被放行。现在列表中的名称只对以下程序有效：文件名相同的系统程序、由已安装应用的开发者团队签名的程序，或从已安装应用的文件夹中运行的程序。
> **如果更新后某个应用不再使用显卡绘制**，请固定它的位置：
> `sudo /usr/local/navi48/python/bin/python3 -I -B /usr/local/navi48/apps/apps2.py --allow "/路径/App.app"`（关闭：`--ident off`，或启动参数
> `navi48-appident=0`）。（2）**为 WindowServer 保留显存：** 以前一个应用可以占满显存，使桌面在重启前无法继续工作。现在应用必须为 WindowServer
> 留出一部分（16 GB 显卡约 1.9 GB）；超出的请求改用系统内存。**因此应用看到的显存比以前少：** 在 16 GB 显卡上 DaVinci Resolve 显示 13.2 GB（以前为
> 15.9 GB）。启动参数 `navi48-wsreserve=<MiB>` 设置保留量，`0` 关闭该规则。（3）**不同应用的窗口在显卡上相互隔离**，并修复了一些较小的漏洞
> （放在 `/private/tmp` 和 `/private/var/tmp` 中的文件、损坏的着色器文件、安装程序未卸载的 EFI 分区、中途停止的安装、Uninstall）。**Adobe AMD Fix
> 现为 1.2**；如果您在使用，请覆盖安装 1.1。更新方法：RDNA4 Install -> Update，重启一次；macOS 会再次要求“允许”RDNA4FB，请在重启前允许。
> 已在一块 RX 9070 XT（4K 160 Hz + 1080p 165 Hz）上用包含这些文件的试用包运行：使用内核 0.1.166 启动三次，驱动日志中没有错误；所有正在运行的应用都被放行；
> 以“Chess”命名编译的程序被拒绝；一个请求 15 GB 的测试应用没有影响 WindowServer；一次睡眠唤醒；在 Photoshop 打开的情况下由显卡解码 4K VP9 视频。
> 试用中发现 0.1.165 的显存规则有一个错误（一个视频会话被拒绝并改用软件解码）；0.1.166 已修复，触发该错误的情况由主机测试验证，没有再次在显卡上验证。
> 未运行：本安装包自身的 Update、3D 游戏、长时间使用、关闭开关、Uninstall、RX 9060 XT（在显存窗口为 256 MiB 的显卡上，4K 视频可能比以前更早改用软件解码）。
> 详见 [CHANGELOG.md](CHANGELOG.md) 和 [SECURITY.md](SECURITY.md)。

## New in 0.1.6 (11 December 2026)

The kernel driver (0.1.161) and RDNA4FB (0.0.62) changed; both changes were written by [Zephyr-Lyu](https://github.com/Zephyr-Lyu).
Full notes: [Changelog](CHANGELOG.md).

- **A smoother mouse pointer on the 4K monitor at 120 / 144 / 160 Hz.** While the pointer moves the driver reads its position every
  2 ms, writes a new pointer picture in one pass and lets the card cut the pointer in the middle of the screen, where the two halves
  of the 4K picture meet.
- **Optional, off by default: other 4K DisplayPort monitors at 120 Hz and more** (a monitor with DSC, RX 9070 / 9070 XT):
  `sudo nvram navi48-dp4k=1` (or `=2` for 165 / 170 Hz), then restart. Run by its author on one monitor; **not run on the project's test
  Mac**, whose monitor is the reference kind. No system sleep while it is active, and a failed start-up step can leave the screen
  black until the switch is off: read [Known issues](docs/KNOWN_ISSUES.md) first.
- **Updating:** RDNA4 Install -> Update, restart once. The kernel driver and RDNA4FB change; macOS may ask once more to allow
  RDNA4FB.
- Run on one RX 9070 XT with the switch not set: start-ups at 160 Hz and 165 Hz; the 4K monitor at 120 Hz and 144 Hz; two short sleeps
  in one start-up (15 to 20 seconds each, woken with the power button), the second with the 4K monitor at 144 Hz: both monitors came
  back each time. A "Variable" mode was tried too: it can be selected and the desktop stays up at 160 Hz, but variable refresh itself
  did not start, because the monitor's own Adaptive-Sync option was off. Not tried: a long sleep, a single monitor, an RX 9060 XT.

> **Türkçe - 0.1.6'da yeni:** kernel sürücüsü (0.1.161) ve RDNA4FB (0.0.62) değişti; iki değişikliği de Zephyr-Lyu yazdı. (1) **4K
> monitörde 120 / 144 / 160 Hz'de daha akıcı fare imleci:** imleç hareket ederken sürücü konumunu 2 ms'de bir okuyor, yeni imleç
> resmini tek seferde yazıyor ve imleci ekranın ortasında kartın kendisine kestiriyor. (2) **İsteğe bağlı, varsayılan olarak kapalı:
> başka 4K DisplayPort monitörlerde 120 Hz ve üstü** (DSC'li monitör, RX 9070 / 9070 XT): `sudo nvram navi48-dp4k=1` (165 / 170 Hz
> için `=2`), ardından yeniden başlatın. Yazarı tek bir monitörde çalıştırdı; **projenin deneme Mac'inde çalıştırılmadı** (oradaki
> monitör referans türünden). Etkinken sistem uykusu yok; açılıştaki bir adım başarısız olursa ekran, anahtar kapatılana kadar siyah
> kalabilir: önce [Bilinen sorunlar](docs/KNOWN_ISSUES.md) sayfasını okuyun. Güncelleme: RDNA4 Install -> Update, bir kez yeniden
> başlatın; macOS RDNA4FB için bir kez daha izin isteyebilir. Bir RX 9070 XT'de, anahtar ayarlı değilken bir açılış çalıştırıldı
> (160 Hz ve 165 Hz); 4K monitör 120 Hz ve 144 Hz'de de çalıştırıldı; bir açılışta iki kısa uyku ve uyanma denendi (her biri 15-20 saniye, güç
> düğmesiyle uyandırıldı; ikincisi 4K monitör 144 Hz'deyken) ve iki monitör her seferinde geri geldi. Bir "Variable"
> kipi de denendi: seçilebiliyor ve masaüstü 160 Hz'de ayakta kalıyor, ama değişken yenilemenin kendisi başlamadı, çünkü monitörün
> kendi Adaptive-Sync seçeneği kapalıydı. Uzun uyku, tek monitör ve RX 9060 XT denenmedi. Ayrıntılar:
> [CHANGELOG.md](CHANGELOG.md).
>
> **中文 - 0.1.6 新增：** 内核驱动（0.1.161）和 RDNA4FB（0.0.62）有变化；两项改动均由 Zephyr-Lyu 编写。（1）**4K 显示器在 120 / 144 / 160 Hz
> 下鼠标指针更流畅：** 指针移动时驱动每 2 ms 读取一次位置，一次写入新的指针图像，并由显卡在屏幕中线处裁剪指针。（2）**可选、默认关闭：其他 4K
> DisplayPort 显示器的 120 Hz 及以上刷新率**（支持 DSC 的显示器，RX 9070 / 9070 XT）：`sudo nvram navi48-dp4k=1`（165 / 170 Hz 用 `=2`），然后重启。
> 作者在一台显示器上运行过；**项目的测试机没有运行过**（测试机的显示器属于参考型号）。启用时不支持系统睡眠；如果开机时的某一步失败，屏幕可能一直黑屏，
> 直到关闭该开关：请先阅读 [Known issues](docs/KNOWN_ISSUES.md)。更新方法：RDNA4 Install -> Update，重启一次；macOS 可能再次要求“允许”RDNA4FB。
> 已在一块 RX 9070 XT 上、未设置该开关的情况下运行过开机（160 Hz 和 165 Hz）、4K 显示器 120 Hz 和 144 Hz，以及一次开机内两次短时间睡眠唤醒（每次 15 到 20 秒，用电源键唤醒；第二次时 4K 显示器为 144 Hz），两台显示器每次都恢复正常；也测试了“Variable”模式：可以选择，桌面保持在 160 Hz，但可变刷新率本身没有启动，因为显示器自身的 Adaptive-Sync 选项处于关闭状态。未测试长时间睡眠、单显示器和 RX 9060 XT。
> 详见 [CHANGELOG.md](CHANGELOG.md)。

## New in 0.1.5 (10 December 2026)

A fix for 0.1.4; only the kernel driver changed (0.1.160). **If you installed 0.1.4, update.** Full notes: [Changelog](CHANGELOG.md).

- **The desktop comes back after sleep again.** With 0.1.4 it did not come back after a wake on the test Mac (RX 9070 XT, two
  DisplayPort monitors) until a restart: a step that 0.1.4 added for another start-up layout also ran in every wake. It now runs
  only where it belongs. 0.1.3 and earlier do not have the fault.
- **Moving the 4K main monitor after a wake** (the optional `navi48-mainmove=1`): the monitor stayed black on the new output until a
  restart; the move now prepares the new output's link settings first.
- **Updating:** RDNA4 Install -> Update, restart once. From 0.1.4 only the kernel driver in the EFI folder changes.
- Run on one RX 9070 XT: one sleep and wake, then one move of the 4K main monitor. Not tried: a long sleep, a single monitor, an
  RX 9060 XT.

> **Türkçe - 0.1.5'te yeni:** 0.1.4'ün bir hatası düzeltildi; yalnızca kernel sürücüsü değişti (0.1.160). **0.1.4 kurduysanız
> güncelleyin.** (1) **Uykudan sonra masaüstü yine geliyor:** 0.1.4 ile deneme Mac'inde (RX 9070 XT, iki DisplayPort monitör) uykudan
> uyanınca masaüstü yeniden başlatana kadar gelmiyordu; 0.1.4'te başka bir açılış düzeni için eklenen bir adım her uyanmada da
> çalışıyordu. 0.1.3 ve öncesinde bu hata yok. (2) **Uyanmadan sonra 4K ana monitörü taşımak** (isteğe bağlı `navi48-mainmove=1`):
> monitör yeni çıkışta siyah kalıyordu; taşıma artık önce yeni çıkışın bağlantı ayarlarını hazırlıyor. Güncelleme: RDNA4 Install ->
> Update, bir kez yeniden başlatın. Bir RX 9070 XT'de bir uyku ve uyanma, ardından bir taşıma çalıştırıldı; uzun uyku, tek monitör ve
> RX 9060 XT denenmedi. Ayrıntılar: [CHANGELOG.md](CHANGELOG.md).
>
> **中文 - 0.1.5 新增：** 修复 0.1.4 的一个故障，仅内核驱动有变化（0.1.160）。**已安装 0.1.4 的用户请更新。**（1）**睡眠唤醒后桌面恢复正常：**
> 使用 0.1.4 时，测试机（RX 9070 XT、两台 DisplayPort 显示器）唤醒后桌面不出现，只能重启；0.1.3 及更早版本没有此问题。（2）**唤醒后把 4K 主屏
> 换到另一个 DisplayPort 接口**（可选的 `navi48-mainmove=1`）不再黑屏。更新方法：RDNA4 Install -> Update，重启一次。已在一块 RX 9070 XT
> 上运行一次睡眠唤醒和一次换接口；未测试长时间睡眠、单显示器和 RX 9060 XT。详见 [CHANGELOG.md](CHANGELOG.md)。

## New in 0.1.4 (10 December 2026)

For the RX 9070 / 9070 XT; tested on one RX 9070 XT with an ASUS XG27UCS (4K) and a 1080p 165 Hz monitor, both on DisplayPort.
Full notes: [Changelog](CHANGELOG.md) · limits and what was not tried: [Known issues](docs/KNOWN_ISSUES.md) · switches: [Settings guide](docs/SETTINGS.md).

- **The 4K monitor keeps 120 / 144 / 160 Hz as the second display.** The card makes the monitor on the first occupied DisplayPort
  output the main display. When that is another monitor, the 4K monitor on a later output now lists its high rates there too, at
  every drawing size (0.1.3: 60 Hz).
- **A second DisplayPort monitor beside any main monitor** comes up by itself (0.1.3 needed trial switches).
- **Cables can be moved while macOS runs.** The second monitor can go to another DisplayPort output also while a video plays; the 4K
  monitor unplugged and plugged into the same output comes back at its rate.
- **Optional, off by default: move the 4K main monitor to another DisplayPort output while macOS runs.** `sudo nvram navi48-mainmove=1`,
  restart; the picture is back at 160 Hz on the new output about 9 seconds after the plug. Off: `sudo nvram -d navi48-mainmove`.
- **Applications opened right after the start-up get the card** (a 0.1.3 report: Logic Pro opened in the first 2.5 minutes had no
  playhead): the previous boot's allow-list reaches the driver 26 seconds after the start-up instead of after 2.5 minutes.
- **Updating from 0.1.3:** RDNA4 Install -> Update, allow the changed display driver when macOS asks (System Settings -> Privacy &
  Security), restart.

> **Türkçe - 0.1.4'te yeni:** (1) **4K monitör ikinci ekranken de 120 / 144 / 160 Hz:** kart, dolu olan ilk DisplayPort çıkışındaki
> monitörü ana ekran yapar; o başka bir monitörse sonraki çıkıştaki 4K monitör artık orada da yüksek hızlarını listeler (0.1.3: 60 Hz).
> (2) **Her ana monitörün yanında ikinci DisplayPort monitör** kendiliğinden açılır. (3) **Bilgisayar çalışırken kablo değişimi:** ikinci
> monitör video oynarken de başka bir çıkışa taşınabilir; 4K monitör çıkarılıp aynı çıkışa takılınca hızına döner. (4) **İsteğe bağlı,
> varsayılan kapalı:** 4K ana monitörü çalışırken başka bir DisplayPort çıkışına taşımak (`sudo nvram navi48-mainmove=1`, yeniden
> başlatın; görüntü yaklaşık 9 saniyede yeni çıkışta 160 Hz'de geri gelir; kapatmak: `sudo nvram -d navi48-mainmove`). (5) **Açılıştan
> hemen sonra açılan uygulamalar ekran kartını alır** (Logic Pro bildirimi): izin listesi sürücüye 2,5 dakika yerine 26 saniyede ulaşır.
> 0.1.3'ten güncelleme: RDNA4 Install -> Update, macOS sorduğunda değişen ekran sürücüsüne izin verin, yeniden başlatın. Ayrıntılar:
> [CHANGELOG.md](CHANGELOG.md), sınırlar: [docs/KNOWN_ISSUES.md](docs/KNOWN_ISSUES.md).
>
> **中文 - 0.1.4 新增：** 4K 显示器作为副屏时也提供 120 / 144 / 160 Hz；任意主屏旁的第二台 DisplayPort 显示器自动点亮；macOS 运行时可移动线缆
> （副屏在播放视频时也可以）；可选（默认关闭）：运行时把 4K 主屏换到另一个 DisplayPort 接口（`sudo nvram navi48-mainmove=1`）；开机后立即打开的应用
> 可以使用显卡。详见 [CHANGELOG.md](CHANGELOG.md) 与 [docs/KNOWN_ISSUES.md](docs/KNOWN_ISSUES.md)。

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

## What works (proven on an RX 9070 XT, macOS 26.7.2 and 26.7.3)

| Area | State |
|---|---|
| Desktop | WindowServer on the card (Metal). AMFI stays on (each Mac signs its own Metal bundle). SIP is reduced by two bits, `csr-active-config` = `03000000`: [what that opens](SECURITY.md) |
| Displays | DisplayPort 4K at 160 Hz + a second monitor at 165 Hz, whichever of the two is the main display (0.1.4); modes and rates from the monitor's EDID; HDMI 2.0 up to 165 Hz |
| Hot-plug | second monitor plugged / unplugged / moved while running, also while a video plays; optional (0.1.4, off by default): the 4K main monitor moved to another DisplayPort output while running, see [Settings guide](docs/SETTINGS.md) |
| Metal | Metal 3 for apps (Metal 4 layer for applications), OpenGL through Apple's GL-on-Metal renderer |
| WebGL | Google Maps (vector map) in Edge: 3D textures and their mipmaps, MSAA, integer vertex attributes (Navi48Metal 231-234) |
| Scaled HiDPI | 4K in a scaled mode (e.g. 3008x1692): only finished frames reach the screen (glass sidebars no longer flicker; Navi48Metal 235) |
| Video decode | H.264, HEVC (Main / Main10), VP9 on the card's VCN; Edge, Brave, Firefox, VLC, QuickTime. AV1 (8/10-bit, up to 4096x2304) in Safari and Edge, no browser extension needed; Safari also VP9 (YouTube live) and H.264 / HEVC on the card, see [AV1 hardware decoding](docs/SETTINGS.md#av1-hardware-decoding-youtube-safari-edge) |
| Video encode | H.264 and HEVC hardware encoders through VideoToolbox (OBS, ffmpeg `*_videotoolbox`) |
| Fans | the card's own curve by default; Quiet / Cool presets and "fans always on" in RDNA4 Settings; a custom five-point curve (NVRAM `navi48-fan-curve`) verified on the card |
| Temperatures | hot spot and fan in the accelerator's statistics (always); edge / memory / power from the driver's reading when the video engine is idle; SMC keys for iStat Menus through `tools/smcnavi48gpu` |
| RX 9060 XT (Navi 44) | experimental: desktop, Metal and two monitors work on a tester's card; see [Known issues](docs/KNOWN_ISSUES.md) |

Known issues: see [Known issues](docs/KNOWN_ISSUES.md).

## Cards it has run on

The boards recorded in this repo's notes and issues. The developer also has reports from users of other RX 9070 XT and RX 9060 XT
cards that it runs without problems; if your board is not in the table, an issue with the board make, the monitors and the version helps.

| Card | Board | Who | What ran | Reported with |
|---|---|---|---|---|
| RX 9070 XT | PowerColor (PCI subsystem 148c:2435) | the developer, daily use | everything in the table above | 0.1.10 |
| RX 9070 XT | XFX (one of them a Swift) | users (issues [#2](../../issues/2), [#3](../../issues/3)) | desktop with Metal, a 2560 x 1440 144 Hz monitor on DisplayPort | rc6c - rc6v |
| RX 9060 XT | Sapphire PULSE (1da2:a493) | two testers and one more user | desktop with Metal, DisplayPort + HDMI, HDMI as the only display, hardware video; Geekbench 7 Metal 89 469 and 97 573 | rc4r - rc6x |

What is open on these boards (sleep in the XFX RX 9070 XT report, single dark frames on the RX 9060 XT): [Known issues](docs/KNOWN_ISSUES.md).

> **Türkçe:** Tabloda bu depoda kayıtlı kartlar var. Geliştiriciye başka RX 9070 XT ve RX 9060 XT kartlarından da sorunsuz çalıştığı
> bildirildi; kartınız tabloda yoksa kart markasını, monitörlerinizi ve sürümü yazan bir bildirim (issue) listeyi büyütür.

## Install

Download the DMG from [Releases](../../releases/latest), read `READ FIRST.txt` in it, **back up your EFI folder to a USB stick**,
open **RDNA4 Install** and follow the steps. Everything the installer changes, the manual way and what to expect on the
first boot: [docs/INSTALL.md](docs/INSTALL.md).

**Going back.** While macOS starts: **Applications -> RDNA4 -> RDNA4 Uninstall** removes the driver and puts your OpenCore
`config.plist` back as it was before the install. If the Mac does not reach the desktop: choose
**"RDNA4: Remove the driver (restore the pre-install config)"** in the OpenCore boot menu (the installer adds this entry), or
start from the USB stick with your EFI copy. By hand: [Manual uninstall](installer/README-INSTALL.md#manual-uninstall).

> **Türkçe (geri dönüş):** macOS açılıyorsa **Applications -> RDNA4 -> RDNA4 Uninstall** sürücüyü kaldırır ve OpenCore
> `config.plist` dosyanızı kurulumdan önceki haline getirir. Masaüstü gelmiyorsa OpenCore açılış menüsünde
> **"RDNA4: Remove the driver (restore the pre-install config)"** girdisini seçin ya da EFI yedeğinizin olduğu USB'den açın.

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
