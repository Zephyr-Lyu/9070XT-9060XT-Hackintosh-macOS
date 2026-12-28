# Changelog

What changed for users in each release. Downloads and the full notes of every release (also the ones not listed
here) are on the [Releases](https://github.com/ekremx25/9070XT-9060XT-Hackintosh-macOS/releases) page.

## 1.0.1

Install it over 1.0 with RDNA4 Install > Update and restart. Your settings stay. RDNA4 Control 1.18.5 and Adobe AMD Fix 1.2 are unchanged.

- **Cooler and quieter at the desktop (#37, found and measured by Zephyr-Lyu)** — On some systems the graphics core never went idle and stayed near 3350 MHz. It rests now. On the reporter's RX 9070 XT the desktop went from 108–122 W to 47–50 W. It ran on two RX 9070 XT cards (one Intel board, one AMD board), not yet on an RX 9060 XT. If something goes wrong after the update, `sudo nvram navi48-dbalign=2` and a restart bring the old behaviour back.
- **Wake from sleep** — The 4K main display could blink and then stay black after a wake. We saw it once, on one RX 9070 XT with a test build. The display clocks are now set before the display is lit. Three wakes in a row were fine since; please report it if you still see it.
- **Start on a busy Mac (by poorlymac, #38)** — When login items kept the Mac busy, the start-up check could refuse a healthy start, and the next start came up without acceleration. A slow answer is now asked again, inside the same two minutes.
- **Photos (by poorlymac, #42)** — Apple Photos draws on the card.
- **Shadow of the Tomb Raider** — No more black patches on Lara and the soldiers, and the light from the game's light probes is there. Checked in the game on one RX 9070 XT at 2560×1440; not run on an RX 9060 XT.
- **X-Plane 12 (by poorlymac, #39–#41)** — Found in its own folder, lit correctly and drawn with less work per frame.

## 1.0


RDNA4 1.0 improves how macOS Tahoe identifies identical monitors and reconnects slow DisplayPort displays. The driver handles padded AUX replies and leaves mirroring to macOS.

- **Tested on RX 9070 XT** · Two DisplayPort displays at 160 and 165 Hz, both 10-bit. HDR was active on the 160 Hz display. Hardware VP9 playback was active after two sleep cycles.
- **HDMI** · #30 reports the measured firmware refresh rate when it matches EDID. Switching 60–75 Hz on primary HDMI remains unsupported. #35 adds an experimental secondary HDMI-D path for boards with reordered AUX lines. The reported 300 MHz limit prevents 4K60 RGB.
- **Known limitations** · RX 9060 XT and the new HDMI path need hardware validation. Scrolling in Safari with HDR can briefly show older content.

Keep a bootable EFI USB drive available. Verify the DMG against the checksums before updating.


## 0.10.10

### English

**Fix of 26 December, same version number (Metal driver 312)**

- **3D pages in the browser (WebGL)** — Games and other pages that draw a lit 3D scene with one shadow map, as many three.js pages do, stayed black and slowed the whole desktop down. Their shaders were refused, and every triangle of the scene then painted the whole picture. These shaders are translated now. If a shader is ever missing in an application, that part is simply not drawn.
- **Safari** — A page's compiled shaders can now be saved. Before, saving always failed, so they were compiled again at every start.
- **Which download you have** — RDNA4 Install shows the Metal driver: the first 0.10.10 download has 311, the one with this fix 312. Nothing else is different. If you have the first one, install the new one over it and restart.

**Overclocking and undervolting (RDNA4 Control -> Overclocking)**

- **Live readings** — Voltage, target and real GPU clock, VRAM clock, GPU load, VRAM in use, watts, fan speed, three temperatures (edge, hot spot, VRAM) and what holds the card back. "Show charts" draws the last minutes.
- **Power limit** — In percent or in watts, up and down inside the card's own limits (70 to 110 % on our RX 9070 XT). Applies at once.
- **GPU clock** — Highest clock from 500 MHz below to 300 MHz above stock, and a lowest clock from 300 to 2000 MHz.
- **VRAM clock** — Up to 2800 MHz (RX 9070 family). If the card does not reach the chosen clock, that session has no high refresh rate and the next start uses stock values.
- **Voltage** — Up to 120 mV below stock. Above stock is not possible.
- **Ready-made modes** — Stock, Eco, Medium, Mild and Turbo with one click. Every value can also be typed in or moved one by one with - and +.
- **Apply and Revert** — Nothing changes until you press Apply. Voltage, clocks and VRAM apply after a restart.
- **Protection after a freeze** — If the Mac froze or was forced off, the card starts at its stock values and the page says so. To go back by hand: `sudo nvram navi48-tune=0:0`, then restart.

**Profiles that switch with the app**

- **Up to eight profiles** — Each has its own power limit, highest and lowest GPU clock and busy boost. They change at once when the app starts, and back when it ends.
- **Rules** — "An app is running" or "an app is in front", one or several, all or any of them. Choose the app from a list of the apps and Steam games on the Mac, or with Browse.
- **Daily** — A ready-made profile for everyday work: at most 1500 MHz and a lower power limit while a browser or another everyday app is in front.
- **Manage** — Copy settings from another profile, rename, change the order, export to a file and import. The menu and the pages show the profile the card is using.
- **Values for the start** — Every profile keeps its own voltage, clock offset and VRAM clock. You choose which profile's values the card gets at the next start.
- **While a video plays** — With a DisplayPort main monitor above 60 Hz the profile changes and the video goes on. At 60 Hz the change can wait for the video.
- RDNA4 Control must be running. When it is closed, the card goes back to Default within about two minutes.

**Busy boost**

- **Smart** — New setting beside Off and Always: games and heavy programs keep the card at full clock; browsers, video and window drawing do not. An update keeps the setting you have.
- **For single apps** — An app can have its own busy boost without a profile.
- **No restart** — A change applies at once.

**Window, menu bar and fan**

- **New window** — Profile, pages, Apply and Revert on the left, the settings on the right. A double click at the top enlarges it.
- **Panel in the menu bar** — Readings, profiles, busy boost, fan modes and Zero RPM with one click.
- **Menu bar readings** — You choose what is shown, in which order and how. They go on behind a full-screen game.
- **Opens at login** — Can be switched off in the panel.
- **Fan** — The card's own fan control or your own curve, and a Zero RPM switch. Applies after a restart.
- **Languages** — English, Turkish, Japanese and Simplified Chinese.

**Driver (kernel driver 0.1.210)**

- **Metal speed** — Since the versions of 6 December, window drawing made the card rest between two bursts of work, which cost about 5 % in Geekbench 7. That is fixed.
- **Readings during video** — Clocks, voltage, watts and load are read while a video plays too, with a DisplayPort main monitor above 60 Hz.
- **Sleep** — The driver ends its background work on the card completely before the card goes to sleep.
- Except for the Metal fix at the top, the Metal driver, the Vulkan driver and all other files are those of 0.10.9.

**Known issues**

- Tested on one RX 9070 XT only, among others with Rise of the Tomb Raider and Euro Truck Simulator 2; not on an RX 9060 XT. If the driver cannot find a card's limits, the overclocking settings stay off there.
- Too low a voltage or too high a clock can freeze the Mac. It froze once in our tests, with -60 mV and a raised VRAM clock. Go in small steps.
- The screen can go black for a moment when HDR is turned on.

**Installation**

- Keep a bootable EFI backup. Verify the downloads with `SHA256SUMS-0.10.10.txt`, open `RDNA4-macOS-0.10.10.dmg`, run RDNA4 Install and restart. If macOS asks, allow the system extensions in System Settings > Privacy & Security before you restart.
- The new pages need `RDNA4-Control-1.18.5.dmg`: drag the app into Applications and replace the old one.
- Adobe AMD Fix 1.2 is optional and unchanged.

The idea and the layout of the Overclocking page and the profiles come from [LACT](https://github.com/ilya-zlobintsev/LACT) for Linux, the idea of the menu bar panel from [RyzenStatus](https://github.com/DrogaBox/ryzenstatus-utils). No code of either is used.

### Türkçe

**26 Aralık düzeltmesi, sürüm numarası aynı (Metal sürücüsü 312)**

- **Tarayıcıda 3B sayfalar (WebGL)** — Tek gölge haritalı, ışıklı bir 3B sahne çizen oyunlar ve sayfalar (birçok three.js sayfası böyledir) siyah kalıyor ve bütün masaüstünü yavaşlatıyordu. Gölgelendiricileri reddediliyor, sahnenin her üçgeni de bütün resmi boyuyordu. Bu gölgelendiriciler artık çevriliyor. Bir uygulamada gölgelendirici yine eksik kalırsa yalnızca o parça çizilmez.
- **Safari** — Sayfaların derlenmiş gölgelendiricileri artık kaydedilebiliyor. Önceden kayıt hep başarısız oluyor, her açılışta yeniden derleniyorlardı.
- **Hangi dosya sizde** — RDNA4 Install, Metal sürücüsünü gösterir: ilk 0.10.10 dosyasında 311, bu düzeltmeyi içeren dosyada 312 yazar. Başka fark yoktur. Sizde ilki varsa yenisini üzerine kurup yeniden başlatın.

**Hız aşırtma ve voltaj düşürme (RDNA4 Control -> Overclocking)**

- **Anlık değerler** — Voltaj, hedef ve gerçek GPU hızı, VRAM hızı, GPU yükü, kullanılan VRAM, watt, fan devri, üç sıcaklık (kenar, en sıcak nokta, VRAM) ve kartı neyin sınırladığı. "Show charts" son dakikaların grafiğini çizer.
- **Güç sınırı** — Yüzde ya da watt olarak, kartın kendi sınırları içinde aşağı ve yukarı (bizim RX 9070 XT'de %70-110). Hemen geçerli olur.
- **GPU hızı** — En yüksek hız fabrika değerinin 500 MHz altından 300 MHz üstüne kadar, en düşük hız 300-2000 MHz arasında ayarlanır.
- **VRAM hızı** — 2800 MHz'e kadar (RX 9070 ailesi). Kart seçilen hıza ulaşamazsa o oturumda yüksek yenileme hızı olmaz, sonraki açılış fabrika değerleriyle yapılır.
- **Voltaj** — Fabrika değerinin en çok 120 mV altı. Fabrika değerinin üstüne çıkılamaz.
- **Hazır modlar** — Stock, Eco, Medium, Mild ve Turbo tek tıkla. Her değer elle yazılabilir ya da - ve + ile tek tek değiştirilebilir.
- **Apply ve Revert** — Apply'a basana kadar hiçbir şey değişmez. Voltaj, hızlar ve VRAM yeniden başlatınca geçerli olur.
- **Donmadan sonra koruma** — Mac donduysa ya da zorla kapatıldıysa kart fabrika değerleriyle açılır, sayfa da bunu söyler. Elle geri almak için: `sudo nvram navi48-tune=0:0`, sonra yeniden başlatın.

**Uygulamayla değişen profiller**

- **En çok sekiz profil** — Her birinin kendi güç sınırı, en yüksek ve en düşük GPU hızı ve busy boost ayarı var. Uygulama açılınca hemen geçer, kapanınca geri döner.
- **Kurallar** — "Uygulama çalışıyor" ya da "uygulama önde"; bir ya da birkaç kural, hepsi ya da herhangi biri. Uygulamayı Mac'teki uygulamaların ve Steam oyunlarının listesinden ya da Browse ile seçin.
- **Daily** — Günlük işler için hazır profil: tarayıcı ya da başka bir günlük uygulama öndeyken en çok 1500 MHz ve daha düşük güç sınırı.
- **Yönetim** — Başka bir profilden ayar kopyalama, yeniden adlandırma, sıralama, dosyaya aktarma ve dosyadan alma. Menü ve sayfalar kartın o an kullandığı profili gösterir.
- **Açılış değerleri** — Her profil kendi voltajını, hız farkını ve VRAM hızını saklar. Kartın sonraki açılışta hangi profilin değerlerini alacağını siz seçersiniz.
- **Video oynarken** — Ana monitör DisplayPort'ta ve 60 Hz'in üzerindeyse profil değişir, video durmaz. 60 Hz'de değişiklik videoyu bekleyebilir.
- RDNA4 Control açık olmalıdır. Kapatılırsa kart yaklaşık iki dakika içinde Default'a döner.

**Busy boost**

- **Smart** — Off ve Always'in yanında yeni seçenek: oyunlar ve ağır programlar kartı en yüksek hızda tutar; tarayıcı, video ve pencere çizimi tutmaz. Güncelleme sizin ayarınızı değiştirmez.
- **Tek uygulama için** — Bir uygulamaya profil açmadan kendi busy boost'u verilebilir.
- **Yeniden başlatma yok** — Değişiklik hemen geçerli olur.

**Pencere, menü çubuğu ve fan**

- **Yeni pencere** — Solda profil, sayfalar, Apply ve Revert; sağda ayarlar. Üst kısmına çift tıklayınca büyür.
- **Menü çubuğu paneli** — Değerler, profiller, busy boost, fan modları ve Zero RPM tek tıkla.
- **Menü çubuğundaki değerler** — Neyin, hangi sırayla ve nasıl görüneceğini siz seçersiniz. Tam ekran oyunun arkasında da güncellenir.
- **Girişte açılır** — Panelden kapatılabilir.
- **Fan** — Kartın kendi fan denetimi ya da kendi eğriniz, ayrıca Zero RPM düğmesi. Yeniden başlatınca geçerli olur.
- **Diller** — İngilizce, Türkçe, Japonca ve Basitleştirilmiş Çince.

**Sürücü (çekirdek sürücüsü 0.1.210)**

- **Metal hızı** — 6 Aralık sürümlerinden beri pencere çizimi, kartı iki iş arasında dinlenmeye geçiriyor ve Geekbench 7'de yaklaşık %5 kaybettiriyordu. Düzeltildi.
- **Video oynarken değerler** — Ana monitör DisplayPort'ta ve 60 Hz'in üzerindeyse hız, voltaj, watt ve yük video oynarken de okunur.
- **Uyku** — Kart uykuya geçmeden önce sürücü karttaki arka plan işini tamamen bitirir.
- En üstteki Metal düzeltmesi dışında Metal sürücüsü, Vulkan sürücüsü ve diğer bütün dosyalar 0.10.9'dakilerle aynıdır.

**Bilinen sorunlar**

- Yalnızca bir RX 9070 XT'de denendi (Rise of the Tomb Raider ve Euro Truck Simulator 2 ile de), RX 9060 XT'de denenmedi. Sürücü kartın sınırlarını bulamazsa hız aşırtma ayarları o kartta kapalı kalır.
- Fazla düşük voltaj ya da fazla yüksek hız Mac'i dondurabilir. Testlerimizde -60 mV ve yükseltilmiş VRAM hızıyla bir kez dondu. Küçük adımlarla gidin.
- HDR açılırken ekran kısa süre kararabilir.

**Kurulum**

- Önyüklenebilir bir EFI yedeği bulundurun. Dosyaları `SHA256SUMS-0.10.10.txt` ile doğrulayın, `RDNA4-macOS-0.10.10.dmg` dosyasını açın, RDNA4 Install'ı çalıştırıp yeniden başlatın. macOS sorarsa yeniden başlatmadan önce Sistem Ayarları > Gizlilik ve Güvenlik bölümünden sistem uzantılarına izin verin.
- Yeni sayfalar için `RDNA4-Control-1.18.5.dmg` gerekir: uygulamayı Uygulamalar klasörüne sürükleyip eskisinin yerine koyun.
- İsteğe bağlı Adobe AMD Fix 1.2 değişmedi.

Overclocking sayfasının ve profillerin fikri ve yerleşimi Linux'taki [LACT](https://github.com/ilya-zlobintsev/LACT)'tan, menü çubuğu panelinin fikri [RyzenStatus](https://github.com/DrogaBox/ryzenstatus-utils)'tan geliyor. İkisinin de kodu kullanılmadı.

### 简体中文

**12 月 26 日的修复，版本号不变（Metal 驱动 312）**

- **浏览器中的 3D 页面（WebGL）** — 绘制带光照且使用一张阴影贴图的 3D 场景的游戏和页面（许多 three.js 页面如此）此前显示为黑色，并拖慢整个桌面。它们的着色器被拒绝，场景中的每个三角形随后都会涂满整个画面。现在这些着色器可以正常转换。如果应用中仍有着色器缺失，只是不绘制那一部分。
- **Safari** — 现在可以保存页面已编译的着色器。此前保存总是失败，每次启动都要重新编译。
- **如何区分下载文件** — RDNA4 Install 会显示 Metal 驱动版本：最初的 0.10.10 下载为 311，包含此修复的为 312。其他内容完全相同。如果您安装的是最初的版本，请直接覆盖安装新版本并重启。

**超频与降压（RDNA4 Control -> Overclocking）**

- **实时读数** — 电压、目标与实际 GPU 频率、显存频率、GPU 负载、已用显存、功耗、风扇转速、三个温度（边缘、热点、显存）以及当前的限制原因。“Show charts”显示最近几分钟的曲线。
- **功耗上限** — 以百分比或瓦特设置，在显卡自身限制内可升可降（我们的 RX 9070 XT 为 70 至 110 %）。立即生效。
- **GPU 频率** — 最高频率可比出厂值低 500 MHz 至高 300 MHz；最低频率可设为 300 至 2000 MHz。
- **显存频率** — 最高 2800 MHz（RX 9070 系列）。如果显卡达不到所选频率，本次启动没有高刷新率，下次启动使用出厂值。
- **电压** — 最多比出厂值低 120 mV，不能高于出厂值。
- **预设模式** — Stock、Eco、Medium、Mild 和 Turbo，一键选择。所有数值都可以直接输入，或用 - 和 + 逐一调整。
- **Apply 与 Revert** — 点击 Apply 之前不会有任何改变。电压、频率和显存在重启后生效。
- **死机后的保护** — 如果 Mac 死机或被强制关机，显卡会以出厂值启动，页面上会有说明。手动恢复：`sudo nvram navi48-tune=0:0`，然后重启。

**随应用切换的配置文件**

- **最多八个配置文件** — 各有自己的功耗上限、最高和最低 GPU 频率以及 busy boost。应用启动时立即切换，应用结束时恢复。
- **规则** — “应用正在运行”或“应用在最前面”，可设一条或多条，满足全部或任意一条。可从本机应用和 Steam 游戏的列表中选择，或用 Browse 选择。
- **Daily** — 日常使用的现成配置：浏览器或其他日常应用在最前面时，最高 1500 MHz，功耗上限更低。
- **管理** — 从其他配置文件复制设置、重命名、调整顺序、导出到文件和导入。菜单和页面显示显卡当前使用的配置文件。
- **启动时的数值** — 每个配置文件保存自己的电压、频率偏移和显存频率。由您选择显卡下次启动时使用哪个配置文件的数值。
- **播放视频时** — 主显示器使用 DisplayPort 且高于 60 Hz 时，配置文件会切换，视频不会中断。在 60 Hz 下，切换可能要等视频结束。
- RDNA4 Control 必须保持运行。关闭后，显卡会在约两分钟内回到 Default。

**Busy boost**

- **Smart** — 在 Off 和 Always 之外的新选项：游戏和高负载程序让显卡保持最高频率；浏览器、视频和窗口绘制则不会。更新会保留您现有的设置。
- **单个应用** — 无需配置文件，也可以为某个应用单独设置 busy boost。
- **无需重启** — 更改立即生效。

**窗口、菜单栏和风扇**

- **全新窗口** — 左侧是配置文件、页面、Apply 和 Revert，右侧是设置。双击顶部可放大窗口。
- **菜单栏面板** — 读数、配置文件、busy boost、风扇模式和 Zero RPM，一键操作。
- **菜单栏读数** — 显示哪些内容、顺序和样式都由您决定。全屏游戏时也会继续更新。
- **登录时打开** — 可在面板中关闭。
- **风扇** — 使用显卡自身的风扇控制或自定义曲线，另有 Zero RPM 开关。重启后生效。
- **语言** — 英语、土耳其语、日语和简体中文。

**驱动（内核驱动 0.1.210）**

- **Metal 性能** — 自 12 月 6 日的版本起，窗口绘制会让显卡在两段工作之间进入休息状态，Geekbench 7 因此损失约 5 %。现已修复。
- **播放视频时的读数** — 主显示器使用 DisplayPort 且高于 60 Hz 时，播放视频期间也能读取频率、电压、功耗和负载。
- **睡眠** — 显卡进入睡眠之前，驱动会完全结束其在显卡上的后台工作。
- 除顶部的 Metal 修复外，Metal 驱动、Vulkan 驱动和其他所有文件与 0.10.9 相同。

**已知问题**

- 只在一台 RX 9070 XT 上测试过（包括《古墓丽影：崛起》和 Euro Truck Simulator 2），没有在 RX 9060 XT 上测试。如果驱动找不到显卡的限制值，超频设置在该显卡上保持关闭。
- 电压过低或频率过高会使 Mac 死机。我们的测试中，在 -60 mV 和提高显存频率时死机过一次。请小步调整。
- 开启 HDR 时屏幕可能短暂变黑。

**安装**

- 请保留可启动的 EFI 备份。使用 `SHA256SUMS-0.10.10.txt` 校验下载文件，打开 `RDNA4-macOS-0.10.10.dmg`，运行 RDNA4 Install 后重启。如果 macOS 询问，请在重启前到“系统设置 > 隐私与安全性”中允许系统扩展。
- 新页面需要 `RDNA4-Control-1.18.5.dmg`：把应用拖入“应用程序”文件夹并替换旧版本。
- 可选工具 Adobe AMD Fix 1.2 保持不变。

Overclocking 页面和配置文件的思路与布局来自 Linux 上的 [LACT](https://github.com/ilya-zlobintsev/LACT)，菜单栏面板的思路来自 [RyzenStatus](https://github.com/DrogaBox/ryzenstatus-utils)。两者的代码均未使用。

## 0.10.9

### English

- **OpenGL programs (Minecraft Java 1.21 and older)** — The driver does much less work for every object it draws. For 1,000 draws it used to prepare 1,990 new resource lists; now it prepares about 50. Measured in Minecraft 1.21.11 on an RX 9060 XT by moka12579, who wrote this change (#36). In our own test program with 4,000 draws per frame, an RX 9070 XT went from about 70 to 128 fps. How much a game gains depends on the scene and the processor.
- **HDMI monitor on XFX RX 9070 XT cards** — On cards that connect their DisplayPort sockets in a different order, such as the XFX Swift, a monitor on HDMI stayed dark beside a DisplayPort monitor. It is now switched on, at 1920x1080 and 60 Hz. No one has run this on such a card yet. To turn it off: `sudo nvram navi48-noforeignhdmi=1`, then restart. A second DisplayPort monitor is still not supported on these cards.
- **Starting with a small picture** — When the PC started in 1280x1024 or 1024x768, the driver refused to start and macOS drew everything with the processor. This was found in a user's report and is fixed; a start in that size has not been confirmed yet.
- **Vulkan games** — RDNA4's own Vulkan driver writes to the card's memory in larger pieces, and a game no longer waits for the card at every frame. The gain was not measured. Only games switched in RDNA4 Vulkan Games use this driver.
- **RX 9060 XT** — The Metal driver now identifies this card correctly. By moka12579 (#16).
- **Known issues** — The whole package was tested on one RX 9070 XT. The OpenGL change also ran on an RX 9060 XT, the rest did not. The screen can go black for a moment when HDR is turned on.
- **Installation** — Keep a bootable EFI backup. Verify the download with `SHA256SUMS-0.10.9.txt`, open `RDNA4-macOS-0.10.9.dmg`, run RDNA4 Install and restart. If macOS asks, allow the system extensions in System Settings > Privacy & Security before you restart. RDNA4 Control 1.2.3 and Adobe AMD Fix 1.2 are optional and unchanged.

### Türkçe

- **OpenGL programları (Minecraft Java 1.21 ve öncesi)** — Sürücü çizdiği her nesne için artık çok daha az iş yapıyor. 1.000 çizimde 1.990 yeni kaynak listesi hazırlıyordu, şimdi yaklaşık 50 hazırlıyor. Değişikliği yazan moka12579 bunu RX 9060 XT'de Minecraft 1.21.11 ile ölçtü (#36). Karede 4.000 çizim yapan kendi test programımızda RX 9070 XT yaklaşık 70 FPS'ten 128 FPS'e çıktı. Bir oyunun ne kadar hızlanacağı sahneye ve işlemciye bağlı.
- **XFX RX 9070 XT kartlarda HDMI monitör** — DisplayPort yuvalarını farklı sırayla bağlayan kartlarda (örneğin XFX Swift), DisplayPort monitörün yanındaki HDMI monitör karanlık kalıyordu. Artık 1920x1080, 60 Hz'de açılıyor. Böyle bir kartta henüz kimse denemedi. Kapatmak için: `sudo nvram navi48-noforeignhdmi=1`, sonra yeniden başlatın. Bu kartlarda ikinci DisplayPort monitör hâlâ desteklenmiyor.
- **Küçük görüntüyle açılış** — Bilgisayar 1280x1024 ya da 1024x768 ile açıldığında sürücü başlamayı reddediyor, her şeyi işlemci çiziyordu. Bir kullanıcının raporunda bulundu ve düzeltildi; bu boyutta bir açılış henüz doğrulanmadı.
- **Vulkan oyunları** — RDNA4'ün kendi Vulkan sürücüsü kartın belleğine artık daha büyük parçalar hâlinde yazıyor, oyun da her karede kartı beklemiyor. Kazanç ölçülmedi. Bu sürücüyü yalnızca RDNA4 Vulkan Games ile çevrilen oyunlar kullanır.
- **RX 9060 XT** — Metal sürücüsü bu kartı artık doğru tanıyor. moka12579 yazdı (#16).
- **Bilinen sorunlar** — Paketin tamamı tek bir RX 9070 XT'de denendi. OpenGL değişikliği RX 9060 XT'de de çalıştırıldı, kalanı o kartta denenmedi. HDR açılırken ekran kısa süre kararabilir.
- **Kurulum** — Önyüklenebilir bir EFI yedeği bulundurun. Dosyayı `SHA256SUMS-0.10.9.txt` ile doğrulayın, `RDNA4-macOS-0.10.9.dmg` dosyasını açın, RDNA4 Install'ı çalıştırıp yeniden başlatın. macOS sorarsa yeniden başlatmadan önce Sistem Ayarları > Gizlilik ve Güvenlik bölümünden sistem uzantılarına izin verin. İsteğe bağlı RDNA4 Control 1.2.3 ve Adobe AMD Fix 1.2 değişmedi.

### 简体中文

- **OpenGL 程序（Minecraft Java 1.21 及更早版本）** — 驱动绘制每个物体时的工作量大幅减少。以前每 1,000 次绘制要准备 1,990 个新的资源列表，现在约为 50 个。这项改动由 moka12579 编写（#36），并由其在 RX 9060 XT 上用 Minecraft 1.21.11 测得。在我们自己的测试程序中（每帧 4,000 次绘制），RX 9070 XT 从约 70 fps 提高到 128 fps。游戏能提高多少取决于场景和处理器。
- **XFX RX 9070 XT 上的 HDMI 显示器** — 有些显卡的 DisplayPort 接口连接顺序不同（例如 XFX Swift），在这些显卡上，与 DisplayPort 显示器同时使用的 HDMI 显示器一直不亮。现在它会以 1920x1080、60 Hz 点亮。尚未有人在这类显卡上实际运行过。关闭方法：执行 `sudo nvram navi48-noforeignhdmi=1` 后重启。这类显卡仍不支持第二台 DisplayPort 显示器。
- **以小分辨率启动** — 电脑以 1280x1024 或 1024x768 启动时，驱动会拒绝启动，所有画面都由处理器绘制。该问题在一位用户的报告中发现，现已修复；尚未有人确认以该分辨率启动的结果。
- **Vulkan 游戏** — RDNA4 自带的 Vulkan 驱动现在以更大的数据块写入显存，游戏也不再每帧都等待显卡。提升幅度没有测量。只有在 RDNA4 Vulkan Games 中切换过的游戏才使用此驱动。
- **RX 9060 XT** — Metal 驱动现在能正确识别这款显卡。由 moka12579 编写（#16）。
- **已知问题** — 完整安装包只在一台 RX 9070 XT 上测试过。OpenGL 改动也在 RX 9060 XT 上运行过，其余部分没有。开启 HDR 时屏幕可能短暂变黑。
- **安装** — 请保留可启动的 EFI 备份。使用 `SHA256SUMS-0.10.9.txt` 校验下载文件，打开 `RDNA4-macOS-0.10.9.dmg`，运行 RDNA4 Install 后重启。如果 macOS 询问，请在重启前到“系统设置 > 隐私与安全性”中允许系统扩展。可选工具 RDNA4 Control 1.2.3 和 Adobe AMD Fix 1.2 保持不变。

## 0.10.8

### English

- **Smooth windows and desktop switching** — Resizing windows and switching between desktops stuttered, most of all with HDR on. The driver kept new window pictures in system memory and copied the picture macOS makes of a whole desktop there about 55 times a second. Both now stay on the card. Tested on an RX 9070 XT with a 4K 160 Hz monitor: a frame of a desktop switch now waits at most 32 ms for the card; before, up to 176 ms.
- **Hardware video with one DisplayPort monitor (RX 9070 / 9070 XT)** — With a single monitor that is not the tested 4K model, the card's video engine was refused at every refresh rate and videos were decoded by the processor. It now starts by itself up to 2560x1440 at 144 Hz, without a setting. Confirmed by a tester with 4K VP9 in Chrome at 60 Hz; 144 Hz has not been seen in a report yet. If the picture is disturbed there while a video plays, add the boot-arg `navi48-vcnpix=533`.
- **Minecraft gets the graphics card by itself** — Minecraft runs in a Java that its launcher downloads. The driver did not know that program, so macOS drew the game with the processor and it froze. The Java of Mojang's launcher and of Legacy Launcher is now recognised. Minecraft 26.4.1 (Vulkan) ran at about 107 fps at 5120x2880 on an RX 9070 XT.
- **Vulkan games** — RDNA4's own Vulkan driver now contains two fixes by moka12579: Euro Truck Simulator 2 no longer asks for memory in a loop because of its large reflection picture, and an RX 9060 XT is identified correctly. Finished frames now stay on the card on their way to the screen; since 11 December they went through system memory. Euro Truck Simulator 2 at 2560x1440 went from 80-85 to 110-120 fps on an RX 9070 XT. Only games switched in RDNA4 Vulkan Games use this driver.
- **RX 9060 XT** — The desktop now goes first when a game keeps the card busy, as on the RX 9070 family. Not measured on that card yet.
- **Known issues** — This release was not tested on an RX 9060 XT. Older Minecraft versions (1.21 and earlier) draw with OpenGL and need much more processor time than 26.2 and later with Vulkan. The screen can go black for a moment when HDR is turned on.
- **Installation** — Keep a bootable EFI backup. Verify the download with `SHA256SUMS-0.10.8.txt`, open `RDNA4-macOS-0.10.8.dmg`, run RDNA4 Install and restart. If macOS asks, allow the system extensions in System Settings > Privacy & Security before you restart. RDNA4 Control 1.2.3 and Adobe AMD Fix 1.2 are optional and unchanged.

### Türkçe

- **Akıcı pencereler ve masaüstü geçişi** — Pencereleri büyütüp küçültürken ve masaüstleri arasında geçerken takılma oluyordu, en çok da HDR açıkken. Sürücü yeni pencere görüntülerini sistem belleğinde tutuyor, macOS'un bütün masaüstünden oluşturduğu görüntüyü de saniyede yaklaşık 55 kez oraya kopyalıyordu. İkisi de artık kartta kalıyor. RX 9070 XT ve 4K 160 Hz monitörle denendi: masaüstü geçişinde bir kare kartı en fazla 32 ms bekliyor, önceden 176 ms'ye kadar çıkıyordu.
- **Tek DisplayPort monitörde donanımla video (RX 9070 / 9070 XT)** — Denenen 4K model dışındaki tek bir monitörde kartın video motoru hiçbir yenileme hızında açılmıyor, videoları işlemci çözüyordu. Artık 144 Hz'de 2560x1440'a kadar ayar gerektirmeden kendiliğinden açılıyor. Bir testçi 60 Hz'de Chrome'da 4K VP9 ile doğruladı; 144 Hz henüz bir raporda görülmedi. Orada video oynarken görüntü bozulursa boot-arg `navi48-vcnpix=533` ekleyin.
- **Minecraft ekran kartını kendiliğinden kullanıyor** — Minecraft, launcher'ının indirdiği bir Java ile çalışıyor. Sürücü bu programı tanımadığı için oyunu işlemci çiziyor ve oyun donuyordu. Mojang'ın launcher'ının ve Legacy Launcher'ın Java'sı artık tanınıyor. Minecraft 26.4.1 (Vulkan), RX 9070 XT'de 5120x2880 çözünürlükte yaklaşık 107 FPS ile çalıştı.
- **Vulkan oyunları** — RDNA4'ün kendi Vulkan sürücüsünde artık moka12579'un iki düzeltmesi var: Euro Truck Simulator 2 büyük yansıma görüntüsü yüzünden döngüye girip durmadan bellek istemiyor, RX 9060 XT de doğru tanınıyor. Hazır kareler ekrana giderken artık kartta kalıyor; 11 Aralık'tan beri sistem belleğinden geçiyordu. Euro Truck Simulator 2, RX 9070 XT'de 2560x1440 çözünürlükte 80-85 FPS'ten 110-120 FPS'e çıktı. Bu sürücüyü yalnızca RDNA4 Vulkan Games ile çevrilen oyunlar kullanır.
- **RX 9060 XT** — Bir oyun kartı meşgul ederken masaüstü artık RX 9070 ailesindeki gibi öncelikli. O kartta henüz ölçülmedi.
- **Bilinen sorunlar** — Bu sürüm RX 9060 XT üzerinde denenmedi. Eski Minecraft sürümleri (1.21 ve öncesi) OpenGL ile çiziyor ve Vulkan kullanan 26.2 ve sonrasına göre işlemciyi çok daha fazla yoruyor. HDR açılırken ekran kısa süre kararabilir.
- **Kurulum** — Önyüklenebilir bir EFI yedeği bulundurun. Dosyayı `SHA256SUMS-0.10.8.txt` ile doğrulayın, `RDNA4-macOS-0.10.8.dmg` dosyasını açın, RDNA4 Install'ı çalıştırıp yeniden başlatın. macOS sorarsa yeniden başlatmadan önce Sistem Ayarları > Gizlilik ve Güvenlik bölümünden sistem uzantılarına izin verin. İsteğe bağlı RDNA4 Control 1.2.3 ve Adobe AMD Fix 1.2 değişmedi.

### 简体中文

- **窗口和桌面切换更流畅** — 调整窗口大小和切换桌面时会卡顿，开启 HDR 时最明显。驱动此前把新窗口的图像放在系统内存里，并且每秒约 55 次把 macOS 生成的整个桌面图像复制到系统内存。现在两者都保留在显卡上。已在 RX 9070 XT 和 4K 160 Hz 显示器上测试：切换桌面时，一帧等待显卡的时间最多 32 毫秒，此前最多 176 毫秒。
- **只接一台 DisplayPort 显示器时的硬件视频（RX 9070 / 9070 XT）** — 如果唯一的显示器不是我们测试过的 4K 型号，显卡的视频引擎在任何刷新率下都无法启动，视频由处理器解码。现在最高到 2560x1440 的 144 Hz 都会自动启动，无需任何设置。一位测试者已在 60 Hz 下用 Chrome 播放 4K VP9 确认；144 Hz 尚未在报告中得到验证。如果在该刷新率下播放视频时画面异常，请添加 boot-arg `navi48-vcnpix=533`。
- **Minecraft 自动使用显卡** — Minecraft 使用启动器自行下载的 Java 运行。驱动此前不认识这个程序，游戏只能由处理器绘制，因此会卡死。现在可以识别 Mojang 启动器和 Legacy Launcher 的 Java。Minecraft 26.4.1（Vulkan）在 RX 9070 XT 上以 5120x2880 运行，约 107 fps。
- **Vulkan 游戏** — RDNA4 自带的 Vulkan 驱动现在包含 moka12579 的两项修复：Euro Truck Simulator 2 不再因为很大的反射图像而循环申请内存；RX 9060 XT 能被正确识别。完成的画面在送往屏幕时现在保留在显卡上；自 12 月 11 日以来，它们一直经过系统内存。在 RX 9070 XT 上以 2560x1440 运行 Euro Truck Simulator 2 时，帧率从 80-85 fps 提高到 110-120 fps。只有在 RDNA4 Vulkan Games 中切换过的游戏才使用此驱动。
- **RX 9060 XT** — 游戏占满显卡时，桌面现在会优先处理，与 RX 9070 系列相同。尚未在该显卡上测量效果。
- **已知问题** — 本版本未在 RX 9060 XT 上测试。旧版 Minecraft（1.21 及更早）使用 OpenGL 绘制，处理器负担比使用 Vulkan 的 26.2 及更新版本大得多。开启 HDR 时屏幕可能短暂变黑。
- **安装** — 请保留可启动的 EFI 备份。使用 `SHA256SUMS-0.10.8.txt` 校验下载文件，打开 `RDNA4-macOS-0.10.8.dmg`，运行 RDNA4 Install 后重启。如果 macOS 询问，请在重启前到“系统设置 > 隐私与安全性”中允许系统扩展。可选工具 RDNA4 Control 1.2.3 和 Adobe AMD Fix 1.2 保持不变。

## 0.10.7

This download replaces an earlier 0.10.7 (kernel 0.1.188, Metal 302) that was online for a short time on 23 December.

### English

- **Smooth HDR** — With HDR on, the desktop and videos stuttered, and the graphics card was almost fully busy. macOS draws an HDR desktop into very large pictures, and the driver kept them in system memory instead of on the card. They now stay on the card. Tested on an RX 9070 XT with a 4K 160 Hz monitor, YouTube HDR in Edge.
- **HDR video uses less of the graphics card** — macOS prepares an HDR video picture again at every screen refresh, even when the picture has not changed: about 160 times a second for a 60 fps video on a 160 Hz monitor. Repeats are now copied on the card instead. With a 4K HDR video on an RX 9070 XT, WindowServer's share of the card went from 35 % to 24 %. The processor load stays about the same.
- **Login screen with HDR on** — The login screen showed wrong colours until the monitor had changed to its high refresh rate. Fixed. While the rate changes, the screen is black for about two seconds.
- **HDR with "Variable" refresh rate** — Both together made the screen flicker slightly. While HDR is on, a display set to "Variable" now runs at its highest fixed rate, also when HDR is switched on while a video plays. The variable range comes back when HDR is off and no video plays. To have both anyway: boot-arg `navi48-vrrhdr=1`.
- **Sound over DisplayPort (optional, off)** — The second DisplayPort monitor can now be a macOS sound output, for example for headphones plugged into the monitor. The monitor must report that it takes sound. One monitor at a time; with three displays a lit HDMI monitor comes first. The sound pauses for a few seconds when that monitor changes its refresh rate. It is not installed by default: see the folder `Monitor Sound (optional)` on the DMG (called `HDMI Sound (optional)` in 0.10.6). If you turned HDMI sound on with 0.10.6, run its script once more to get this version. Tested on an RX 9070 XT with one monitor.
- **Known issues** — The screen can go black for a moment when HDR is turned on. With one monitor, or on the main monitor, there is no sound output yet. This release was not tested on an RX 9060 XT.
- **Installation** — Keep a bootable EFI backup. Verify the download with `SHA256SUMS-0.10.7.txt`, open `RDNA4-macOS-0.10.7.dmg`, run RDNA4 Install and restart. RDNA4 Control 1.2.3 and Adobe AMD Fix 1.2 are optional and unchanged.

### Türkçe

- **Akıcı HDR** — HDR açıkken masaüstü ve videolar kasıyordu, ekran kartı neredeyse tamamen doluyordu. macOS, HDR masaüstünü çok büyük görüntülere çiziyor; sürücü bunları kart yerine sistem belleğinde tutuyordu. Artık kartta kalıyorlar. RX 9070 XT ve 4K 160 Hz monitörle, Edge'de YouTube HDR ile denendi.
- **HDR video ekran kartını daha az kullanıyor** — macOS, HDR video görüntüsünü değişmemiş olsa bile her ekran yenilemesinde yeniden hazırlıyor: 160 Hz monitörde 60 fps video için saniyede yaklaşık 160 kez. Tekrarlar artık kartın içinde kopyalanıyor. RX 9070 XT'de 4K HDR video oynarken WindowServer'ın kart kullanımı %35'ten %24'e indi. İşlemci yükü aşağı yukarı aynı kalıyor.
- **HDR açıkken giriş ekranı** — Monitör yüksek yenileme hızına geçene kadar giriş ekranının renkleri bozuk görünüyordu. Düzeltildi. Hız değişirken ekran yaklaşık iki saniye siyah kalır.
- **HDR ile "Değişken" yenileme hızı** — İkisi birlikteyken ekran hafifçe titriyordu. HDR açıkken "Değişken" seçili ekran artık en yüksek sabit hızında çalışıyor; HDR video oynarken açılsa da böyle. HDR kapalıyken ve video oynamıyorken değişken hız geri gelir. İkisini yine de birlikte kullanmak için: boot-arg `navi48-vrrhdr=1`.
- **DisplayPort üzerinden ses (isteğe bağlı, kapalı)** — İkinci DisplayPort monitör artık macOS'ta ses çıkışı olabilir; örneğin monitöre takılı kulaklık için. Monitörün ses desteğini bildirmesi gerekir. Aynı anda tek monitör; üç ekranda açık HDMI monitör önceliklidir. O monitörün yenileme hızı değişirken ses birkaç saniye kesilir. Kendiliğinden kurulmaz: DMG'deki `Monitor Sound (optional)` klasörüne bakın (0.10.6'da adı `HDMI Sound (optional)` idi). HDMI sesini 0.10.6 ile açtıysanız bu sürüme geçmek için betiği bir kez daha çalıştırın. RX 9070 XT üzerinde tek bir monitörle denendi.
- **Bilinen sorunlar** — HDR açılırken ekran kısa süre kararabilir. Tek monitörde ve ana monitörde henüz ses çıkışı yok. Bu sürüm RX 9060 XT üzerinde denenmedi.
- **Kurulum** — Önyüklenebilir bir EFI yedeği bulundurun. Dosyayı `SHA256SUMS-0.10.7.txt` ile doğrulayın, `RDNA4-macOS-0.10.7.dmg` dosyasını açın, RDNA4 Install'ı çalıştırıp yeniden başlatın. İsteğe bağlı RDNA4 Control 1.2.3 ve Adobe AMD Fix 1.2 değişmedi.

### 简体中文

- **流畅的 HDR** — 开启 HDR 后，桌面和视频会卡顿，显卡几乎满载。macOS 会把 HDR 桌面绘制到非常大的图像中，而驱动此前把这些图像放在系统内存里，而不是显卡上。现在它们保留在显卡上。已在 RX 9070 XT 和 4K 160 Hz 显示器上用 Edge 播放 YouTube HDR 视频测试。
- **HDR 视频占用的显卡资源更少** — 即使画面没有变化，macOS 也会在每次屏幕刷新时重新处理 HDR 视频画面：在 160 Hz 显示器上播放 60 fps 视频时，每秒约 160 次。现在重复的画面直接在显卡内复制。在 RX 9070 XT 上播放 4K HDR 视频时，WindowServer 的显卡占用从 35 % 降到 24 %。处理器占用基本不变。
- **开启 HDR 时的登录界面** — 在显示器切换到高刷新率之前，登录界面的颜色不正确。现已修复。切换刷新率期间，屏幕会黑屏约两秒。
- **HDR 与“可变”刷新率** — 两者同时使用时画面会轻微闪烁。现在开启 HDR 时，设为“可变”的显示器会以其最高固定刷新率运行，在播放视频时开启 HDR 也是如此。关闭 HDR 且没有播放视频时恢复可变刷新率。如仍想同时使用：boot-arg `navi48-vrrhdr=1`。
- **DisplayPort 声音（可选，默认关闭）** — 第二台 DisplayPort 显示器现在可以作为 macOS 的声音输出，例如用于插在显示器上的耳机。显示器必须报告支持音频。同一时间只能使用一台显示器；三屏布局下优先使用已点亮的 HDMI 显示器。该显示器更改刷新率时，声音会中断几秒。默认不安装：请查看 DMG 中的 `Monitor Sound (optional)` 文件夹（0.10.6 中名为 `HDMI Sound (optional)`）。如果您在 0.10.6 中启用了 HDMI 声音，请再运行一次脚本以更新到此版本。已在 RX 9070 XT 上用一台显示器测试。
- **已知问题** — 开启 HDR 时屏幕可能短暂变黑。仅连接一台显示器时，以及在主显示器上，暂无声音输出。本版本未在 RX 9060 XT 上测试。
- **安装** — 请保留可启动的 EFI 备份。使用 `SHA256SUMS-0.10.7.txt` 校验下载文件，打开 `RDNA4-macOS-0.10.7.dmg`，运行 RDNA4 Install 后重启。可选工具 RDNA4 Control 1.2.3 和 Adobe AMD Fix 1.2 保持不变。

## 0.10.6

### English

- **HDR on a 4K DisplayPort monitor** — HDR now also works when the 4K monitor is the second DisplayPort display, with correct colours from the login screen on. Tested on an RX 9070 XT.
- **10 bits per colour on every monitor that has it** — On RX 9070 / 9070 XT, macOS now uses 10-bit colour by itself on each DisplayPort monitor whose own data and connection carry it right after login. Before, a command was needed and only the main monitor could do it. HDR is not required. An HDMI monitor on its own or as the third display stays at 8-bit. To go back: `Tools/depth 24` from the DMG.
- **4K and 1440p monitors at start** — RDNA4 Install sets OpenCore `UEFI -> Output -> Resolution` to `Max` when it is empty or below 2560 pixels wide. A 4K main monitor started at 1920x1080 did not work properly. A larger value you chose is kept, and Uninstall restores the old one.
- **One monitor on HDMI** — The driver took a single HDMI monitor for a second display and started without acceleration. Fixed; confirmed by a tester on an RX 9070 with a 4K HDMI display. The video engine was also blocked in this layout. That second fix has not been tested on a card yet.
- **Slow starts with `-v`** — A slow boot console no longer holds up the driver: most log lines go to the driver's own log only.
- **System volume stays sealed** — RDNA4 Install no longer adds the AV1 decoder to the macOS system volume, so `authenticated-root` can stay enabled. Safari decodes H.264, HEVC and 8-bit VP9 on the card without it. If you already use the AV1 decoder, it stays and is updated.
- **Three displays: right picture on each monitor** — On an RX 9070 / 9070 XT with two DisplayPort monitors and one HDMI monitor, the second and third monitor showed each other's desktop. Fixed. If they are still exchanged, set NVRAM `navi48-m6order=2` and restart.
- **Three displays: sleep** — The HDMI monitor stayed without a picture after sleep; it now comes back with the other two. After a wake the second and third monitor could also show the same picture, or change between an older and a newer one, often only after logging out. Fixed: the driver now tells macOS that the displays are awake and recognises new display surfaces. Tested on an RX 9070 XT with several sleeps in a row. As before, real sleep needs the tested 4K main monitor; with other main monitors Sleep only turns the displays off.
- **Shutdown** — The distorted picture at shutdown and restart is gone; the screens turn black instead.
- **First start after installing or updating** — Parts of the login screen could be pink while shaders were being prepared. They are now left out until they are ready. Not yet confirmed on a fresh installation.
- **Sound over HDMI (optional, off)** — In the same three-display setup the HDMI monitor can be a macOS sound output. It is not installed by default: see the folder `HDMI Sound (optional)` on the DMG. Tested with one monitor on an RX 9070 XT. On an RX 9060 XT it is experimental and has not been tried. No sound over DisplayPort yet.
- **Known issues** — HDR together with a variable refresh rate: the screen can flicker slightly (seen on an RX 9070 XT with a 4K 160 Hz monitor). Choose a fixed rate instead of "Variable" in System Settings > Displays > Refresh Rate; the flicker is then gone. The screen can also go black for a moment when HDR is turned on; that is being looked at. This release was not tested on an RX 9060 XT.
- **Installation** — Keep a bootable EFI backup. Verify the download with `SHA256SUMS-0.10.6.txt`, open `RDNA4-macOS-0.10.6.dmg`, run RDNA4 Install and restart.

### Türkçe

- **4K DisplayPort ekranda HDR** — HDR artık 4K ekran ikinci DisplayPort ekranı olduğunda da çalışıyor; renkler giriş ekranından itibaren doğru. RX 9070 XT üzerinde denendi.
- **Destekleyen her monitörde renk başına 10 bit** — RX 9070 / 9070 XT'de macOS artık kendisi ve bağlantısı 10 bit taşıyan her DisplayPort monitörü girişten hemen sonra kendiliğinden 10 bit kullanıyor. Önceden bir komut gerekiyordu ve yalnızca ana monitörde oluyordu. HDR şart değil. Tek başına veya üçüncü ekran olarak HDMI'daki monitör 8 bit kalır. Geri dönmek için DMG'deki `Tools/depth 24`.
- **Açılışta 4K ve 1440p ekranlar** — RDNA4 Install, OpenCore `UEFI -> Output -> Resolution` değeri boşsa veya 2560 pikselden darsa onu `Max` yapıyor. 1920x1080 ile açılan 4K ana ekran düzgün çalışmıyordu. Sizin seçtiğiniz daha büyük bir değere dokunulmaz; kaldırınca eski değer geri gelir.
- **HDMI'da tek ekran** — Sürücü tek HDMI ekranı ikinci ekran sanıyor ve hızlandırma olmadan açılıyordu. Düzeltildi; bir kullanıcı RX 9070 ve 4K HDMI ekranla doğruladı. Bu düzende video çözücü de engelleniyordu. Bu ikinci düzeltme henüz bir kartta denenmedi.
- **`-v` ile yavaş açılış** — Yavaş açılış konsolu artık sürücüyü bekletmiyor: günlük satırlarının çoğu yalnızca sürücünün kendi günlüğüne yazılıyor.
- **Sistem bölümü mühürlü kalıyor** — RDNA4 Install artık AV1 çözücüsünü macOS sistem bölümüne eklemiyor, bu yüzden `authenticated-root` açık kalabilir. Safari H.264, HEVC ve 8-bit VP9'u onsuz da kartta çözer. AV1 çözücüsünü zaten kullanıyorsanız kalır ve güncellenir.
- **Üç ekran: her monitörde doğru görüntü** — RX 9070 / 9070 XT'de iki DisplayPort ve bir HDMI monitör bağlıyken ikinci ve üçüncü monitör birbirinin masaüstünü gösteriyordu. Düzeltildi. Hâlâ yer değiştirmişlerse NVRAM'de `navi48-m6order=2` ayarlayıp yeniden başlatın.
- **Üç ekran: uyku** — HDMI monitöre uykudan sonra görüntü gelmiyordu; artık diğer ikisiyle birlikte geri geliyor. Uyandıktan sonra, çoğu zaman oturum kapatılınca, ikinci ve üçüncü monitör aynı görüntüyü gösterebiliyor ya da eski ve yeni görüntü arasında gidip gelebiliyordu. Düzeltildi: sürücü artık ekranların uyandığını macOS'a bildiriyor ve yeni ekran yüzeylerini tanıyor. RX 9070 XT üzerinde art arda birkaç uykuyla denendi. Gerçek uyku eskisi gibi denenmiş 4K ana monitörü gerektiriyor; başka ana monitörlerde Uyku yalnızca ekranları kapatır.
- **Kapanış** — Kapanırken ve yeniden başlatırken çıkan bozuk görüntü artık yok; ekranlar siyah oluyor.
- **Kurulum veya güncellemeden sonraki ilk açılış** — Gölgelendiriciler hazırlanırken giriş ekranının bazı bölümleri pembe olabiliyordu. Artık hazır olana kadar çizilmiyorlar. Yeni bir kurulumda henüz doğrulanmadı.
- **HDMI üzerinden ses (isteğe bağlı, kapalı)** — Aynı üç ekranlı düzende HDMI monitör macOS'ta ses çıkışı olabilir. Kendiliğinden kurulmaz: DMG'deki `HDMI Sound (optional)` klasörüne bakın. RX 9070 XT üzerinde tek bir monitörle denendi. RX 9060 XT'de deneyseldir, henüz denenmedi. DisplayPort üzerinden ses henüz yok.
- **Bilinen sorunlar** — HDR ile değişken yenileme hızı birlikte: ekran hafif titreyebilir (4K 160 Hz monitörlü bir RX 9070 XT'de görüldü). Sistem Ayarları > Ekranlar > Yenileme Hızı'nda "Değişken" yerine sabit bir hız seçin; titreme geçiyor. HDR açılırken ekran kısa süre kararabilir; bu araştırılıyor. Bu sürüm RX 9060 XT üzerinde denenmedi.
- **Kurulum** — Önyüklenebilir bir EFI yedeği bulundurun. Dosyayı `SHA256SUMS-0.10.6.txt` ile doğrulayın, `RDNA4-macOS-0.10.6.dmg` dosyasını açın, RDNA4 Install'ı çalıştırıp yeniden başlatın.

### 简体中文

- **4K DisplayPort 显示器的 HDR** — 4K 显示器作为第二台 DisplayPort 显示器时也支持 HDR，从登录界面起颜色即正确。已在 RX 9070 XT 上测试。
- **所有支持的显示器自动使用每色 10 位** — 在 RX 9070 / 9070 XT 上，只要 DisplayPort 显示器自身信息和连接都支持 10 位，macOS 会在登录后立即自动使用 10 位颜色。此前需要执行命令，且仅限主显示器。不要求 HDR。单独连接或作为第三台显示器的 HDMI 显示器保持 8 位。恢复 8 位：运行 DMG 中的 `Tools/depth 24`。
- **4K 与 1440p 显示器的启动分辨率** — 如果 OpenCore 的 `UEFI -> Output -> Resolution` 为空或宽度小于 2560 像素，RDNA4 Install 会将其设为 `Max`。此前 4K 主显示器以 1920x1080 启动时无法正常工作。您自行设置的更大数值会保留；卸载时恢复原值。
- **仅连接一台 HDMI 显示器** — 驱动此前会把唯一的 HDMI 显示器误认为第二台显示器，导致启动后没有加速。现已修复，并由一位测试者在 RX 9070 和 4K HDMI 显示器上确认。此布局下视频引擎也会被阻止；这第二项修复尚未在显卡上测试。
- **使用 `-v` 时启动缓慢** — 缓慢的启动控制台不再拖慢驱动：大部分日志只写入驱动自己的日志。
- **系统卷保持密封** — RDNA4 Install 不再向 macOS 系统卷添加 AV1 解码器，因此 `authenticated-root` 可以保持启用。没有它，Safari 仍可用显卡解码 H.264、HEVC 和 8 位 VP9。如果您已在使用 AV1 解码器，它会保留并更新。
- **三台显示器：画面不再互换** — RX 9070 / 9070 XT 连接两台 DisplayPort 显示器和一台 HDMI 显示器时，第二台与第三台显示器会显示对方的桌面。现已修复。如果仍然互换，请设置 NVRAM `navi48-m6order=2` 并重启。
- **三台显示器：睡眠** — HDMI 显示器在睡眠唤醒后没有画面；现在会与另外两台一起恢复。此外，唤醒后（常在注销之后）第二台和第三台显示器可能显示相同的画面，或在新旧画面之间来回切换。现已修复：驱动会通知 macOS 显示器已唤醒，并能识别新的显示表面。已在 RX 9070 XT 上连续多次睡眠测试。与之前相同，真正的睡眠需要已测试的 4K 主显示器；使用其他主显示器时，“睡眠”只会关闭屏幕。
- **关机** — 关机和重启时的花屏已消失，屏幕会直接变黑。
- **安装或更新后的首次启动** — 着色器准备期间，登录界面的部分区域可能显示为粉色。现在这些部分在准备好之前不会绘制。尚未在全新安装上确认。
- **HDMI 声音（可选，默认关闭）** — 在同样的三屏布局下，HDMI 显示器可以作为 macOS 的声音输出。默认不安装：请查看 DMG 中的 `HDMI Sound (optional)` 文件夹。仅在 RX 9070 XT 上用一台显示器测试过。在 RX 9060 XT 上为实验性功能，尚未测试。暂不支持 DisplayPort 声音。
- **已知问题** — HDR 与可变刷新率同时使用：画面可能轻微闪烁（在连接 4K 160 Hz 显示器的 RX 9070 XT 上出现）。请在“系统设置 > 显示器 > 刷新率”中选择固定刷新率，而不是“可变”，闪烁即会消失。开启 HDR 时屏幕也可能短暂变黑，正在调查。本版本未在 RX 9060 XT 上测试。
- **安装** — 请保留可启动的 EFI 备份。使用 `SHA256SUMS-0.10.6.txt` 校验下载文件，打开 `RDNA4-macOS-0.10.6.dmg`，运行 RDNA4 Install 后重启。

## 0.10.5

### English

- **Sleep and GPU video decoding** — On a dual-DisplayPort RX 9070 XT, opening a video after S3 wake could freeze the browser and desktop. The driver now waits for the first display to become active before sending the pending display count and memory watermark table. It stages video firmware before playback and checks that the hardware consumes the first command.
- **Verified on RX 9070 XT** — After wake, the 4K monitor returned to 160 Hz, the 1080p monitor returned to 165 Hz, and the GPU decoded 1080p AV1. All 76 kernel host tests passed.
- **Experimental configurations** — The driver can now select other supported DP port pairs and restore a secondary HDMI display with DP as the primary. These new routes and the RX 9060 XT have not been hardware-tested with this release. Existing RX 9060 XT sleep settings are preserved. The new wake path excludes HDMI as the primary display and three-display layouts. Available rates depend on the monitor and link.
- **Installation** — Keep a bootable EFI backup. Verify the downloads with `SHA256SUMS-0.10.5.txt`, install `RDNA4-macOS-0.10.5.dmg` and restart. RDNA4 Control 1.2.3 and Adobe AMD Fix 1.2 are optional and unchanged.

### Türkçe

- **Uyku ve GPU ile video çözme** — İki DisplayPort ekran bağlı RX 9070 XT’de uykudan sonra video açıldığında tarayıcı ve masaüstü donabiliyordu. Sürücü artık bekleyen ekran sayısı ve bellek zamanlama tablosu bildirimlerini ilk ekran etkinleşince gönderiyor. Oynatma başlamadan önce video motorunun mikro kodunu yüklüyor ve ilk komutun işlendiğini kontrol ediyor.
- **RX 9070 XT üzerinde doğrulandı** — Uyanışta 4K ekran 160 Hz’e, 1080p ekran 165 Hz’e döndü. GPU, 1080p AV1 videoyu çözdü. 76 çekirdek testinin tamamı geçti.
- **Deneysel yapılandırmalar** — Sürücü artık desteklenen diğer DP çıkış çiftlerini seçebiliyor ve ana ekran DP’ye bağlıyken ikinci HDMI ekranı geri getirebiliyor. Bu yeni bağlantılar ve RX 9060 XT bu sürümle fiziksel donanımda denenmedi. RX 9060 XT’nin mevcut uyku ayarları korunuyor. HDMI ana ekran ve üç ekranlı düzenler yeni uyanış yolunun dışında. Kullanılabilen hızlar monitöre ve bağlantıya bağlı.
- **Kurulum** — Önyüklenebilir bir EFI yedeği bulundurun. Dosyaları `SHA256SUMS-0.10.5.txt` ile doğrulayın, `RDNA4-macOS-0.10.5.dmg` paketini kurup yeniden başlatın. İsteğe bağlı RDNA4 Control 1.2.3 ve Adobe AMD Fix 1.2 değişmedi.

### 简体中文

- **睡眠唤醒与 GPU 视频解码** — RX 9070 XT 连接两台 DisplayPort 显示器时，从 S3 睡眠唤醒后打开视频可能导致浏览器和桌面卡死。驱动现在会等到第一台显示器激活后再发送待处理的显示器数量和内存水位表，并在播放前加载视频固件，确认硬件已处理首条命令。
- **RX 9070 XT 实测** — 唤醒后，4K 显示器恢复到 160 Hz，1080p 显示器恢复到 165 Hz，GPU 成功解码 1080p AV1 视频。全部 76 项内核主机测试均已通过。
- **实验性配置** — 新增对其他兼容 DP 端口组合的支持，主屏使用 DP 时可尝试恢复 HDMI 副屏。本版本尚未在这些新连接方式或 RX 9060 XT 上进行实机验证。RX 9060 XT 原有的睡眠设置保持不变。新的唤醒流程不适用于 HDMI 主屏或三屏配置。可用刷新率取决于显示器和连接条件。
- **安装** — 请保留可启动的 EFI 备份。使用 `SHA256SUMS-0.10.5.txt` 校验下载文件，安装 `RDNA4-macOS-0.10.5.dmg` 后重启。可选工具 RDNA4 Control 1.2.3 和 Adobe AMD Fix 1.2 保持不变。

## 0.10.4

### English

- **RX 9070 XT** — Improved GPU video decoding when DisplayPort cables are exchanged or high refresh rates are selected. Supported modes depend on the display and link. After reboot, we verified 3840×2160 AV1 hardware decoding with two displays running at 160 Hz and 165 Hz. The eight-session limit remains unchanged.
- **RX 9060 XT (experimental)** — Added separate decoder connections and recovery improvements. The 16 GiB Navi 44 profile supports up to 16 sessions, an 8 GiB video budget and automatic video clocks. Other profiles retain eight sessions.
- **Three displays** — On ASRock 1849:5407 with two DP monitors and HDMI-C at 1080p60, the driver uses display readiness to prevent swapped images when the second DP link retrains. Set NVRAM `navi48-nohdmi3c=1` to disable the new HDMI path or `navi48-m6arrive=0` to disable ordering correction.
- All 75 kernel host tests passed. This integrated build still needs RX 9060 XT hardware validation. Keep a bootable EFI backup before updating. Install the main DMG and restart. Both extra DMGs are optional and unchanged from 0.10.3.

Thanks to @haxnz-commits for the HEVC and VCN work in #31 and the three-display reports and fixes in #29.

### Türkçe

- **RX 9070 XT** — DisplayPort kablolarının yerleri değiştiğinde veya yüksek yenileme hızı seçildiğinde GPU ile video çözme iyileştirildi. Kullanılabilen modlar ekrana ve bağlantıya bağlı. Yeniden başlatmanın ardından iki ekran 160 Hz ve 165 Hz’de çalışırken 3840×2160 AV1 videonun GPU’da çözüldüğünü doğruladık. Sekiz oturum sınırı korundu.
- **RX 9060 XT (deneysel)** — Her video çözücüye ayrı bağlantı eklendi ve hata sonrası toparlanma iyileştirildi. 16 GiB Navi 44 profili 16 oturuma kadar destek, 8 GiB video belleği bütçesi ve otomatik video saat hızları sunuyor. Diğer profillerde sınır sekiz oturum.
- **Üç ekran** — İki DP monitör ve HDMI-C üzerinden 1080p60 ekran bağlı ASRock 1849:5407 kartlarda sürücü ekranların hazır olma sırasını izliyor. Böylece ikinci DP bağlantısı yeniden kurulurken görüntülerin yer değiştirmesi önleniyor. Yeni HDMI yolunu kapatmak için NVRAM’de `navi48-nohdmi3c=1`, sıralama düzeltmesini kapatmak için `navi48-m6arrive=0` kullanılabilir.
- 75 çekirdek testinin tamamı geçti. Bu sürüm henüz gerçek RX 9060 XT üzerinde doğrulanmadı. Güncellemeden önce açılış yapabilen bir EFI yedeği alın. Ana DMG’yi kurup yeniden başlatın. İki ek DMG isteğe bağlıdır ve 0.10.3’ten beri değişmedi.

#31’deki HEVC ve VCN çalışmaları ile #29’daki üç ekran raporları ve düzeltmeleri için @haxnz-commits’e teşekkürler.

### 简体中文

- **RX 9070 XT** — 改进了交换 DisplayPort 线缆或选择高刷新率后的 GPU 视频解码。可用模式取决于显示器和连接能力。重启后，我们确认两台显示器分别以 160 Hz 和 165 Hz 运行时，GPU 可硬件解码 3840×2160 AV1 视频。会话上限仍为 8 个。
- **RX 9060 XT（实验性）** — 为每个解码器提供独立连接，并改进故障恢复。16 GiB Navi 44 配置支持最多 16 个会话、8 GiB 视频内存预算和自动视频时钟调节。其他配置仍限制为 8 个会话。
- **三屏显示** — 在 ASRock 1849:5407 显卡上连接两台 DP 显示器和一台 HDMI-C 1080p60 显示器时，驱动会根据显示器就绪顺序分配画面，避免第二条 DP 链路重新训练时画面互换。在 NVRAM 中设置 `navi48-nohdmi3c=1` 可关闭新的 HDMI 路径，设置 `navi48-m6arrive=0` 可关闭顺序修正。
- 75 项内核主机测试全部通过。此集成版本尚未在 RX 9060 XT 实机上验证。更新前请备份可启动的 EFI。安装主 DMG 后请重启。两个可选 DMG 与 0.10.3 版本相同。

感谢 @haxnz-commits 在 #31 中对 HEVC 和 VCN 的贡献，以及在 #29 中提供的三屏测试报告和修复方案。

## 0.10.3 (2026-12-17)

The HDMI and refresh-rate fixes below are included with the HDMI video-decode admission fix. The video path had been confirmed on the developer's RX 9070 XT with both displays attached; this release rebuilds that fix together with kernel 0.1.181's display changes as kernel 0.1.182. Metal driver 298 is retained.

Pink shader placeholders on first use (#28) can still appear while a new shader is translated. The same shader should use its saved cache entry on later runs; this release does not add the missing shaders to the initial cache.

Kernel 0.1.181 and Metal driver 298 (issues #15 and #27; both confirmed on the testers' cards with the 0.10.2-hdmi trial builds):

- **RX 9060 XT, HDMI monitor on the first HDMI port (PHY B) beside a DisplayPort monitor (#15).** The Sapphire RX 9060 XT has
  DisplayPort on PHY A and HDMI on PHY B and PHY C; only the PHY C port could be the second display. The PHY B port is now driven
  as the second display too, on by default with the RX 9060 XT desktop step;
  `sudo nvram navi48-nohdmib=1` turns it off. A tester's card ran every hardware step of it; the last build reads the monitor's
  EDID over PHY B's own DDC line (1). `Navi48,HdmiB` / `Navi48,HdmiSecond` say what was decided, and the hot-plug census counts
  DisplayPort and HDMI monitors by the card's own connector table.
- **RX 9060 XT, refresh rates and resolutions of the HDMI monitor on PHY B (#15, 0.1.176).** The monitor now lists its own
  rates from its EDID (the HDMI row adopts the PHY B display as it does on PHY C), without a switch; `sudo nvram
  navi48-nohdmibrates=1` = 1920x1080@60 only. Its larger sizes (a 4K monitor's 3840x2160) are listed only when the card's
  CPU-visible VRAM window is 1 GiB (OpenCore `Booter -> Quirks -> ResizeAppleGpuBars = 10`): with 256 MiB a 4K main display
  alone fills it. Confirmed: 120 Hz and 240 Hz on a tester's HDMI monitor, kept after a restart.
- **RX 9070 / 9070 XT, HDMI monitor beside a main display that is not the qualified 4K one (#27).** The HDMI connector (PHY D)
  was never used beside such a "foreign" main display. It is now brought up as the second display (1920x1080@60) with the
  same switch as a second DisplayPort display beside it (`navi48-foreign2`, on unless 0); the main display keeps its firmware
  mode. `sudo nvram navi48-noforeignhdmi=1` = as before.
- **One-block EDIDs (#27).** A monitor whose EDID has no extension block (an EDID 1.3 DVI monitor on an HDMI-to-DVI cable) was
  refused when its display was handed to macOS: the check wanted a valid second block. Such an EDID is now taken as one block.
- **Second monitor showing the main desktop in turns (#27, Metal 298).** Beside a 2560x1440 main display the 1080p HDMI monitor
  alternated between its own desktop and the main desktop, downsized. The Metal driver's size rule let a surface larger than the
  monitor (same shape, up to twice the width) into its picture; for an HDMI-class monitor it now takes only the HiDPI drawing
  sizes the kernel publishes for that monitor (none below 2560 wide). The surfaces each monitor shows are logged every 10 s, and
  a refused one with its size. Confirmed: the HDMI monitor shows only its own desktop, no flicker.
- **RX 9070 XT, 100-165 Hz on a non-reference main monitor with the verbose boot (#27, 0.1.179).** The step that raises the
  display clock beside such a monitor reads the card's temperature first, inside a 100 ms window. With `-v` in the boot
  arguments every driver log line was also drawn on the boot console (tens of ms each at 2560x1440), so the window ran
  out (`DP-THERMAL-WHY owns_why=1`), the clock stayed at 272 MHz and only 60 Hz was listed. Inside that window the
  lines now go to the driver's own log only (they still reach RDNA4 Report). Confirmed: 60-165 Hz listed, 165 Hz set.
- **RX 9070 XT, 100-165 Hz on the non-reference main monitor with an HDMI monitor connected too (#27, 0.1.180).** Beside the
  HDMI second display the main monitor's rate list was not built at all (that pair had never run), so only 60 Hz was listed
  with both monitors on. The list now runs there as well: the display model checks every rate with the HDMI monitor's 1080p60
  picture on its own pipe beside it (2560x1440 up to 165 Hz fits at the 750 MHz display clock), and a rate change still writes
  only the main monitor's pipe. NVRAM `navi48-nohdmimainrates=1` turns it off. Confirmed together with 0.1.181 below.
- **RX 9070 XT, the display clock step with two monitors and the verbose boot (#27, 0.1.181).** With the HDMI monitor on,
  the step that raises the display clock stopped at the display-fabric clock pin (`failed at dcf-pin`, fault 6 = out of
  time): its firmware messages have a 200 ms budget and each driver log line drawn on the `-v` boot console took about 30 ms.
  The whole clock step now logs to the driver's own log only (still in RDNA4 Report). Confirmed: 2560x1440 at 165 Hz with the
  1080p HDMI monitor on, which stayed stable through the switch. 144 and 165 Hz run at 8 bpc (HBR2 x4 carries 576 MHz at 10 bpc).
- Diagnostics (#27): why the display clock step beside a non-reference main display stops (`DP-THERMAL-WHY`), and the first 64
  changes of the surface table per boot. (0.1.178: the thermal trace lines no longer contain the word RDNA4 Report filters out.)
- The main display's rate list logs every timing of its size it did not list, and why (`Navi48,MainRatesUnlisted`).
- Weather and its widgets are on the seeded Metal allow-list (MapKit draws their maps with Metal).

## 0.10.2 (2026-12-16)

- Admit the standard Xcode Simulator app and four CoreSimulator GPU services through exact executable paths. The main
  CoreSimulator service must discover the host GPU before it enables iOS Metal; SimMetalHost then handles the iOS Metal calls.
- Keep these names in the protected seed set so they are never admitted by name alone. No developer test apps are shipped.
- Verified on RX 9070 XT with Xcode 26.5 / iOS 26.5 x86_64: iOS Metal device discovery, Radeon backend, Liquid Glass capsule
  and glass button rendering, and OFF/ON button interaction. Other versions and workloads remain outside this focused test.
- Only two service files change from 0.10.1; driver binaries and previous wallpaper/shader deadline fixes are retained.
  Restart after Update so CoreSimulator refreshes its host GPU capability. The separate issue #15 trial is not included.

## 0.10.1 (2026-12-16)

- Allow the Macintosh dynamic wallpaper system extension to use the GPU; confirmed on the developer's RX 9070 XT.
- Increase the shader translation/validation/publication deadline from 20 to 120 seconds, retaining the memory limit.
- Package only the three changed service files over 0.10.0; driver binaries are unchanged.
- 45 allow-list host tests and simulated shader deadline checks passed. Xcode/iPhone Simulator Liquid Glass remains untested;
  first-use shader placeholders and the other 0.10.0 limitations remain. The separate issue #15 trial is not included.

## 0.10.0 (2026-12-15)

Kernel 0.1.174, RDNA4FB 0.0.65, Metal 297, video bridge 0.5.14 and AV1/VP9 plug-in 0.2.3.
The release includes #17–#23 display, Metal, shader-cache, memory and video-session changes, plus the xlat12 source split.
#16's Navi44 Mesa change is in source; the DMG retains the tested RADV binaries.

On an RX 9070 XT: installation and restart, 85/85 Metal GPU tests, Safari WebGPU compute and PNG pixel readback passed.
The source tree passed all four CI jobs through #25. RX 9060 XT, the separate #15 HDMI-B trial, new video paths and
sleep/wake have not completed this release's full hardware validation. The ThreadsDynamic indirect-argument limit,
standalone H.264 hardware-acceleration finding and existing IRQ entries are described in the release notes.
[Full release notes and downloads](https://github.com/ekremx25/9070XT-9060XT-Hackintosh-macOS/releases/tag/v0.10.0)

Thank you Zephyr-Lyu for #17–#23 and recovery dependencies, and moka12579 for #16 and earlier ETS2/sensor work.

### Earlier kernel/video development validation

Kernel 0.1.171 and the video decoder 0.5.13: hardware HEVC decode up to 8192 x 4352 (a picture that large goes into the decoder's
own buffer and is copied into the application's picture), and a system-memory picture window for all 8 video sessions (a session
beyond the fourth read each picture out of video memory, about 1 s for 4K 10-bit). The live sessions are published as
`Navi48,VCNSessions` (`ioreg -r -c Navi48Bringup -d 1`). Running on the test Mac: H.264 / HEVC encode and decode right, HEVC 10-bit
4K, 5K and 7652 x 4304 decoded in hardware with every frame the same as the software decoder's. Not run: two 8K videos at once
(the path that frees cached pictures for one), sleep and wake, an RX 9060 XT.

## 0.1.9 (2026-12-12)

**Updated 12 Dec 2026: Metal 294.** DaVinci Resolve 21 effects that showed a green / blue garbage frame are drawn right: some of
Resolve's GPU programs swap the two bytes of a 16-bit value (`llvm.bswap.i16`), which the shader translator did not know, so they
fell back to a placeholder. 760 of the 764 programs in Resolve's cache on the test Mac translate. The DMG on the release page was
replaced; only the Metal driver differs (its files are those of the trial package that ran on the test Mac).

Kernel 0.1.169 and RDNA4FB 0.0.64 changed, pull request #13 by Zephyr-Lyu; Metal 293 and everything else are the files of 0.1.8
(as replaced on 12 Dec 2026). The package is 0.1.8 with those two components replaced; its files are byte for byte those of the
trial package that ran on the test Mac, and both drivers built from a clean copy of the release commit are the same machine code.

- **Power off and restart blank the displays cleanly (kernel 0.1.169).** Before the card is shut down, each DisplayPort stream is
  blanked at a frame boundary, its DSC / HDR packets are switched off while the monitor still listens, and the link is turned off
  (as Linux does); until now the pattern generator painted black over a live stream, and 4K DSC / HDR monitors showed two short
  flashes of garbage before going dark. When WindowServer closes, its last frames are cleared too. A setup the new sequence does
  not cover keeps the old black. Boot-arg `navi48-offblank=0` turns the new sequence off.
- **USB at Shut Down, on every board (kernel 0.1.169).** The stop of the USB controllers at power off (since 0.0.990: the four
  AMD AM5 controllers only) now covers every USB 3 (xHCI) controller: AMD, Intel chipset and Thunderbolt, add-in cards, up to 8.
  It waits up to 0.6 s for macOS to put them to sleep, wakes a sleeping one for 10 ms to clear its port wake bits, stops it and
  switches its wake signal off. For boards that power straight back on after Shut Down. On such a board a USB keyboard can no
  longer switch the PC on from Shut Down. Boot-arg `navi48-usbquiesce=0` = off.
- **Display sleep blanks the right output (RDNA4FB 0.0.64).** The display sleep blanked the first DisplayPort output's stream
  only; it now finds the output the main monitor is on. At 120 Hz and more it is no longer refused while the kernel driver holds
  the link: the stream is blanked without touching the monitor's own power state.
- **Video engine and sleep, sturdier (kernel 0.1.169).** After a failed video job whose engine stop is proven, the engine is
  recovered (at most 8 times per start-up) instead of switched off until the next restart; the other open video sessions end.
  The resume after a wake can no longer run twice; with `navi48-dp4k` the faster rates are not retried while the card draws
  more than its limit right after a wake, and HDR keeps working when such a retry ends at 60 Hz.

Run on the test Mac (RX 9070 XT 16 GB, 32 GB RAM, AMD B840 board, a 4K monitor at 160 Hz and a 1080p monitor at 165 Hz on DisplayPort, `navi48-s3=2`) with the trial package holding these files, installed by Update: a restart, start-ups with no new fault in the driver's log, hardware H.264 and HEVC encode and decode (3 x 2 x 120 frames, every frame right), WebGL 2 right, one sleep and wake (the card back after 11 s; the display was blanked on the right output going in), one Shut Down and a new start with no new fault. The author ran a 4K 170 Hz HDR DSC monitor and an Intel Z890 board.
Not run on the test Mac: a 4K DSC / HDR monitor, an Intel board, a video engine failure (the recovery path), the display's own
idle sleep, a dark wake, an RX 9060 XT.

## 0.1.8 (2026-12-12)

Kernel 0.1.168 and Metal 292 changed; RDNA4FB 0.0.63, the application service, Navi48Accel 0.0.25 and the AV1 / VP9 plug-in 0.2.2
are the files of 0.1.7. Four limits that 0.1.7's security notes listed as open, and pull requests #11 and #12 by Zephyr-Lyu with
a follow-up fix each. The package is 0.1.7 with those two components replaced; its files are byte for byte those of the trial
package that ran on the test Mac (an RX 9070 XT, 32 GB of RAM, 12 Dec 2026), and both drivers built from a clean copy of the
release commit are the same machine code. The package's own Update was not run. What was run on the card is written at each
entry. **Replaced the same day (12 Dec 2026) by a package with Metal 293**: the OpenGL fix below; nothing else in it changed.

- **OpenGL applications that crashed when they copied a frame (Metal 293).** Dubler2 crashed at launch
  (`doesNotRecognizeSelector:` in `n48b_flush_locked`). The wait OpenGL uses before it reads a frame back counted itself in a
  five-slot counter as slot 5, one past the end; the word after that counter is the queue the batch goes to, so each such
  wait moved that pointer by one byte and the next batch was sent to garbage. Present since the first release; the switch
  `n48m-nobatch` hid it because it turns that path off. The wait now counts as a wait, and no count can go past the
  counter again. On the card: a test program that draws and copies the frame into a texture 3000 times with batching on,
  every pixel right; WebGL 1 and 2 right. A tester (RX 9070 XT) ran Dubler2 2.7.2 with Logic Pro for 1.5 minutes with
  batching on: no crash, clean exit.

- **Sleep with the generic 4K DP DSC mode (kernel 0.1.168, pull request #11).** With `navi48-dp4k` the sleep was refused; it
  can now be turned on with NVRAM `navi48-s3dp4k=1` (opt-in, off by default). With that switch the card's resume waits while
  macOS wakes only in the dark (Power Nap) and runs when the display comes on. The clock rebase after the wake also takes the
  external display's floors. Follow-up fix: the dark-wake wait is for `navi48-s3dp4k` only; every other sleeping setup
  (`navi48-s3=1/2`, `navi48-s3foreign=1`) resumes the card 1 s after the wake, as in 0.1.7. And a new sleep that is called off
  after such a wake now resumes the card instead of opening it unresumed (that could leave a black screen).
  Unchanged for everybody who sleeps: HDR and variable refresh are turned off for a moment before every sleep and come back
  after it. On the card (`navi48-s3=2`, the reference monitor, no `navi48-dp4k`): one sleep, the card back after 11 s, both
  displays and the picture right. A 4K DP DSC monitor, a dark wake and a called-off sleep were not run.
- **Metal caches (Metal 292, pull request #12).** Framebuffers, render passes and descriptor sets are kept and reused instead
  of made again for every pass; kill files `n48m-nofbcache`, `n48m-nolayered`, `n48m-nozero284`, `n48m-nofreshclear` are now
  read once per process (`n48m-nobtcache236` once a second). A render pass or framebuffer that cannot be made now fails its
  command buffer. Follow-up fix: the framebuffer of a Metal 4 layered pass whose shader reads the attachment is never cached
  (its views are freed with the command buffer); today that combination is refused before it gets there, so the fix guards
  the day the refusal goes. On the card: a Metal 4 test program ran a layered pass and an attachment-reading pass 5000 times
  each, every pixel right; the two together were refused as expected. Speed was not measured.

- **Switch files (Metal 291, in 0.1.8).** `/private/tmp` is writable by every local user, and five files there did more than turn a
  feature back: `n48m-off` made the Metal driver decline in every process started afterwards, and `n48m-metal4`,
  `n48m-metal4-family`, `n48m-early` (also in `/private/var/tmp`), `n48m-crc` and `n48m-hold` turned test code on. Another user of
  the same Mac could use them against everybody. They now count only as a regular file **owned by root** (`sudo touch
  /private/tmp/n48m-off`); a file of another owner is left where it is and ignored (`n48m-off`: one log line says so). The root
  services that make `n48m-off` at start-up always made it as root. The kept Metal 4 switch
  (`/Library/GPUBundles/Navi48Metal.metal4-on`, root's) is read directly; until 290 the bundle wrote `/private/tmp/n48m-metal4`
  itself, as whichever user loaded it first. The switches that only turn something back (`n48m-no…`) are as they were.
  On the card: a `/private/tmp/n48m-off` made without `sudo` was logged as ignored by a process that loaded the bundle (that
  process was not an admitted application, so it shows the rule, not a drawing application going on); a root-made file was
  not tried with 291.
- **Shader meta (Metal 291, in 0.1.8).** The fields the ray-tracing code, the visible function tables and the Metal 4 threadgroup extra
  read from a shader's meta are checked like the others (`n48_metacheck.h`: a string where an array is read no longer raises in
  the process), and a meta the translator returns in the process goes through the same check as one read from a cache file.
  `test-metacheck.m` 89 checks; the 2,300 meta files in this Mac's caches all still pass. Not this format and not checked: the
  package a tessellation or mesh translation returns in the process.
- **Between applications (kernel 0.1.167, in 0.1.8).** One application could take everything applications may take in VRAM; the next
  one found none (its buffers continued in system memory; a video session was refused and decoded in software). The last part
  (1/64 of the VRAM the driver manages, 64..256 MiB; 241 MiB on the 16 GB test card) now stays for sessions that hold less
  than that. The largest application is told, and gets, that much less: a 16 GB card should show about 13.0 GB (13.2 GB in
  0.1.7; not looked at in an application yet). It is a courtesy, not a wall: a program that opens many sessions gets the small
  holder's part once per session. boot-arg `navi48-appkeep=<MiB>` (0 = off, 16..4096).
  On the card (`tests/live/vramfill.c`): a program asking for 15 GiB was stopped with the part still free (11.25 GiB in VRAM,
  3.75 GiB in system memory); a second one started then got its first 96 MiB in VRAM. It did not get the whole part:
  WindowServer, which no rule holds back, took most of it while the card was full. And the cost showed: a browser helper that
  held 2.2 GB was refused four 56 MiB buffers (they went to system memory) that 0.1.166 would still have placed in VRAM. The
  desktop stayed up; no fault lines beyond the usual.
- **System memory follows the RAM (kernel 0.1.167, in 0.1.8).** A VRAM request that cannot be granted continues in system memory, which
  is wired. The limits were fixed numbers chosen on a 32 GB machine: 6 GiB one application, 10 GiB all. They are now 3/16 and
  5/16 of the RAM, never above those numbers: 32 GB and more as before, 16 GB -> 3 and 5 GiB, 8 GB -> 1.5 and 2.5 GiB. The
  RAM size comes from the boot information; if it cannot be read, or with boot-arg `navi48-sysscale=0`, the fixed numbers apply.
  Not scaled: what an application imports of its own memory (4 GiB per application, inside the total).
  On the card: the test Mac has 32 GB, so its log shows the unchanged 6144 and 10240 MiB; a smaller machine was not run.

## 0.1.7 (2026-12-11)

A security release: kernel 0.1.166, RDNA4FB 0.0.63, Metal 290, the application service and the installer changed; Navi48Accel
0.0.25 and the AV1 / VP9 plug-in 0.2.2 are the files of 0.1.6. Nothing is faster. The package is 0.1.6 (the one with pull requests
#8 and #9) with those components replaced; its files are byte for byte the files of the last trial package that ran on the test
Mac, and both kernel extensions built from a fresh clone of the release commit are the same machine code. The package's own
Update was not run. Adobe AMD Fix on the release page is 1.2 (the hardened `mklpatch.py` below; 1.1 holds the old one). The
entries below are in the order the work was done; each says what was run with the build it describes.

**Hardening after a review of the whole project** (kernel 0.1.162, RDNA4FB 0.0.63, Metal 287).
Run on the test Mac (RX 9070 XT) as a trial package: installed with Update, one start-up, 160 Hz and 165 Hz, no new fault line in
the driver's log, no shader drawn as a fallback. The planted files and the half-way install themselves were exercised only by the
host tests, not on the card; sleep, games and video were not run with this build. **Display:** a FIFO or link planted at a switch-file path (`/private/tmp/n48m-crc`,
`n48m-hold`, `/Users/Shared/RDNA4/hdr-vivid`) made WindowServer wait for ever and stopped the picture; these files are now opened
without waiting and only when they are regular files. WindowServer's pipeline cache and the shared shader cache in
`/private/var/tmp` are used only when they belong to the right user. **Kernel:** a "clear this range" request over an empty range
could hold the driver's lock for tens of millions of steps; missing page tables are now skipped whole. **Installer:** an install
that stops half way puts `config.plist` back by itself and says so (before, the dialog said nothing had changed while the
half-installed driver stayed in the boot config); the copy of `config.plist` is made before anything else; a kext is swapped on
the EFI only after its new copy is complete; Uninstall keeps the `config.plist` you had beside the restored one; a package without
its file list, or with an application the list does not name, is refused. **Services:** the encoder key file counts only when root
made it. **Checks:** the RDNA4FB host tests (12 files that no runner ran; one was out of date) now run with `make test`; CI builds
both kernel extensions; `make lint` fails when a kext's source changed since the last release but its version did not.
What is still open is listed in [SECURITY.md](SECURITY.md).

**Windows of different applications are walled off on the card** (kernel 0.1.164, Metal 289). The copy of a big window surface
that the driver keeps in the card's memory was shared by the surface's number and size alone; a program with access to the card
that guessed them could read or change another application's window pixels. Each copy now has a random token that only processes
holding the surface can read, and the kernel shares the copy only with that token. Run on the test Mac as a trial package
(one start-up, 160 Hz and 165 Hz, about a quarter of an hour): WindowServer attached more than 4,000 times to copies it or an
application had made, no call failed, and the same held after one sleep and wake, a 4K video in a browser with the card's
decoder, Chess and a document in Photoshop. `kernel/navi48-bringup/tests/live/run-shadowprobe.sh` is the attack on the card
itself: a second process that knows a surface's number and size but was never given the surface is answered "none" for the
call older kernels accepted, for the token flag without a token and for six wrong tokens, and macOS refuses it the surface;
the same call with the right token attaches. It passed before and after the sleep. Not tried: a long session, a 3D game
other than Chess, Premiere Pro.

**Four smaller holes closed** (Metal 290; kernel unchanged). Run on the test Mac as a trial package: installed with Update, where
the disk service's log shows the three EFI partitions mounted and each one unmounted again (the two without OpenCore at once, the
chosen one when the update ended); then one start-up with Metal 290: 160 Hz and 165 Hz, 244 pipelines built from the shader
cache with no meta refused and no reflection error, no failed call. Not run: the Adobe service (not installed on that Mac), an
Uninstall, a planted link or a broken shader file outside the host tests, sleep, games and video with this build.
**Adobe AMD Fix:** its service runs as root inside `/Applications/Adobe*`, folders an ordinary user can write. It used to copy,
sign, re-own and swap files by path, so a link put in the right place at the right moment could make root change the owner of,
or write into, another file. Every step now goes through a folder and a file that were opened without following a link and
checked (regular file, one name, sane size); the copy is patched and signed in a folder only root can enter; owner and mode go
on through the open file. A library behind a link is left alone and named in the log. **Uninstall:** games switched by RDNA4
Vulkan Games were put back by a root process that took the game's path from a note in the user's folder; a note naming another
application would have had that application replaced. The restore now runs with the rights of the note's owner; a note that is
a link, belongs to root, or holds `..` is left alone. **Installer:** to find OpenCore the installer mounts every EFI partition and
left them mounted; a mounted EFI has no file owners, so any program could change what the Mac starts from. EFIs the installer
mounted are unmounted again: the ones not chosen when the plan is shown, the chosen one when install, update or uninstall ends,
and on Cancel. An EFI that was mounted before is left as it was. **Metal:** the code that reads a translated shader's SPIR-V and
its `.meta.json` trusted both. A cut-short instruction was read past the end of the module (confirmed with the address
sanitizer on the old code), an id outside the table indexed outside it, a type containing itself never ended, and a string
where the reader expected a dictionary raised an exception in the process (WindowServer included). Both are now checked before
use; `test-spvrefl.c` (97 checks, 30,000 random modules under the sanitizers) and `test-metacheck.m` (47 checks) hold that, and
the 410 real meta files in this Mac's shader cache all still pass. Not covered: the readers of the ray-tracing, visible
function table and Metal 4 extras, which take their meta straight from the translator in the same process.
`installer/build-release.sh --applet` compiles an installer app again from its source (until now a change in
`installer/apps/*.applescript` never reached a package: the apps were copied from the previous release).

**Applications are admitted for what they are, and cannot take WindowServer's memory** (kernel 0.1.165 and 0.1.166; the allow-list
service `apps2.py`). **Identity:** the list of applications that may use the card was a list of names, so a program built
under the name "Chess" was let in. A listed name is now admitted only for a program of the system volume with that file name,
a program signed by the developer team of an installed application, or a program running from the folder of an installed
application without a team; the service sends these "pins" to the kernel by itself and keeps them in step with what is
installed. New: `apps2.py --ident on|off|strict`, `apps2.py --allow /path/to/App.app` (a place pinned by hand, for a program the
discovery does not find), boot-arg `navi48-appident=0`. An application session can now be used only by the process that opened
it. **Memory:** applications leave WindowServer a floor of card memory (16 GB card: about 2 GiB, 8 GB: 1 GiB) and a part of the
CPU-visible pool; all applications' page tables together have a cap; a request past the floor continues in system memory.
Boot-arg `navi48-wsreserve=<MiB>` sets the floor, `0` switches it off. Run on the test Mac (RX 9070 XT) as a trial package:
one start-up, 160 Hz and 165 Hz, the check armed half a minute after the start with 20 pins, every running application admitted
(by team: Edge, Claude, KeePassXC, WireGuard; by folder: two unsigned applications; as system programs: Safari's GPU process,
the video decoder and encoder, Chess); a test program built as "Chess" refused with the log line that names the reason; a test
application asking for 15 GiB got 13 GiB of VRAM and 2 GiB of system memory while WindowServer opened a new window without a
refused or failed call, and the kernel took everything back when it quit
(`kernel/navi48-bringup/tests/live/vramfill.c`); one sleep and wake; a 4K video in a browser decoded by the card; Photoshop
opened. Not run: a 3D game,
`--ident off` and `strict`, a program opened before the check is armed, a Mac with AMFI off, and a card with a small memory
window (RX 9060 XT with a 256 MiB BAR), where a 4K video session may now be refused and decoded in software sooner than before.
**Kernel 0.1.166** loosens one figure of the memory rule after that trial: 0.1.165 kept an eighth of the CPU-visible pool (121 MiB of
968) back from applications, but on the test Mac that pool runs at 80 to 120 MiB free in ordinary use, so with a browser, Photoshop
and a 4K video open one video session was refused and decoded in software, and two small buffers went to system memory. The keep
is now the last 1/32 of the pool (30 MiB there), and a refused video session's log line names the rule that refused it. Run as
a trial package after one restart: Photoshop and a 4K VP9 video together, the video decoded by the card (2873 frames, 0 errors), no
refusal by the rule. The pool was 578 MiB free in that run, so the low-pool case itself was shown by the host test, not on the card.
**If an application you use stops drawing with the card** after this update (a listed program run from a place the discovery does
not scan), `/var/log/navi48-apps.log` and the driver's log name it; pin its place with `--allow /path`. What this does and does
not protect against is in [SECURITY.md](SECURITY.md).

## 0.1.6 (2026-12-11)

**A smoother mouse pointer on the 4K monitor at high refresh rates, and an optional switch for other 4K DisplayPort monitors**
(kernel 0.1.161, RDNA4FB 0.0.62; everything else is 0.1.5's). Both changes were written by
[Zephyr-Lyu](https://github.com/Zephyr-Lyu) (pull requests [#7](https://github.com/ekremx25/9070XT-9060XT-Hackintosh-macOS/pull/7)
and [#6](https://github.com/ekremx25/9070XT-9060XT-Hackintosh-macOS/pull/6)). **The pointer:** on the 4K monitor at 120 / 144 / 160
Hz the pointer could move in visible steps. While it moves, the driver now reads its position every 2 ms (every 8 ms again once it
has rested for 100 ms), places it with the pixel clock of the rate that is live, writes a new pointer picture in one pass, and lets
the card cut the pointer where the two halves of the 4K picture meet in the middle of the screen. On the test Mac at 160 Hz the
pointer moved without stutter. **Other 4K monitors (optional, off by default, RX 9070 / 9070 XT):** `sudo nvram navi48-dp4k=1`, then
a restart, lists 120 Hz and more on a 4K DisplayPort monitor with DSC that is not of the reference kind; `=2` adds the rates that
need a higher display clock (165 / 170 Hz). The driver reads the monitor's timings from its EDID, checks what the monitor says about
DSC, and runs the rates through the engine the reference monitor uses. A monitor that the firmware starts below 4K is switched to 4K
at 60 Hz during the start-up. Its author ran it on one monitor (a P275MV MAX, 4K at 170 Hz). **It has not run on the project's test
Mac**: that Mac's monitor is the reference kind, where the switch does nothing. Limits: no system sleep while it is active; if the
switch to 4K at the start-up fails, the screen can stay black at every start until the switch is off ("Reset NVRAM" in the OpenCore
boot menu, or safe mode, which ignores the switch; then `sudo nvram -d navi48-dp4k`). Run on the test Mac (RX 9070 XT, the 4K main
monitor and a 1080p 165 Hz second monitor, both on DisplayPort) with this package and the switch not set: installed with Update, one
start-up, 160 Hz and 165 Hz, no fault in the driver's log. Added after the release, same day: the 4K monitor at 120 Hz and 144 Hz, and two short sleeps in one
start-up (15 to 20 seconds each, woken with the power button; the second at 144 Hz): both monitors came back each time, no fault in
the log. A "Variable" mode was tried too: it can be selected and the desktop stays up at 160 Hz, but variable refresh itself did not
start, because the monitor's own Adaptive-Sync option was off. Not tried with it: a long sleep, a single monitor, an RX 9060 XT. **Update:** RDNA4 Install -> Update, restart once. The kernel driver (the one in the EFI folder) and
RDNA4FB change; macOS may ask once more to allow RDNA4FB (System Settings -> Privacy & Security): allow it before the restart.

**Türkçe:** **4K monitörde yüksek yenileme hızlarında daha akıcı fare imleci ve başka 4K DisplayPort monitörler için isteğe bağlı
bir anahtar** (kernel 0.1.161, RDNA4FB 0.0.62; gerisi 0.1.5 ile aynı). İki değişikliği de
[Zephyr-Lyu](https://github.com/Zephyr-Lyu) yazdı (pull request
[#7](https://github.com/ekremx25/9070XT-9060XT-Hackintosh-macOS/pull/7) ve
[#6](https://github.com/ekremx25/9070XT-9060XT-Hackintosh-macOS/pull/6)). **İmleç:** 4K monitörde 120 / 144 / 160 Hz'de imleç gözle
görülür adımlarla hareket edebiliyordu. Sürücü artık imleç hareket ederken konumunu 2 ms'de bir okuyor (imleç 100 ms durunca yine 8
ms'de bir), imleci o an çalışan hızın piksel saatine göre yerleştiriyor, yeni imleç resmini tek seferde yazıyor ve 4K görüntünün iki
yarısının ekranın ortasında birleştiği yerde imleci kartın kendisine kestiriyor. Deneme Mac'inde 160 Hz'de imleç takılmadan hareket
etti. **Başka 4K monitörler (isteğe bağlı, varsayılan olarak kapalı, RX 9070 / 9070 XT):** `sudo nvram navi48-dp4k=1`, ardından
yeniden başlatma; referans türünden olmayan, DSC'li bir 4K DisplayPort monitörde 120 Hz ve üstünü listeler. `=2`, daha yüksek ekran
saati isteyen hızları da ekler (165 / 170 Hz). Sürücü monitörün zamanlamalarını EDID'inden okur, monitörün DSC için bildirdiklerini
denetler ve hızları referans monitörün kullandığı motordan geçirir. Ürün yazılımının 4K'nın altında başlattığı bir monitör açılışta
60 Hz'de 4K'ya geçirilir. Yazarı bunu tek bir monitörde çalıştırdı (P275MV MAX, 170 Hz'de 4K). **Projenin deneme Mac'inde
çalıştırılmadı:** o Mac'in monitörü referans türünden, anahtar orada hiçbir şey yapmıyor. Sınırlar: etkinken sistem uykusu yok;
açılıştaki 4K'ya geçiş başarısız olursa ekran, anahtar kapatılana kadar her açılışta siyah kalabilir (OpenCore açılış menüsünde
"Reset NVRAM" ya da anahtarı yok sayan güvenli kip; ardından `sudo nvram -d navi48-dp4k`). Deneme Mac'inde (RX 9070 XT, 4K ana
monitör ve 1080p 165 Hz ikinci monitör, ikisi de DisplayPort) bu paketle, anahtar ayarlı değilken: Update ile kuruldu, bir açılış,
160 Hz ve 165 Hz, sürücü kaydında hata yok. Yayından sonra, aynı gün eklendi: 4K monitör 120 Hz ve 144 Hz'de, ve bir açılışta iki kısa uyku
(her biri 15-20 saniye, güç düğmesiyle uyandırıldı; ikincisi 144 Hz'deyken): iki monitör her seferinde geri geldi, kayıtta hata yok.
Bir "Variable" kipi de denendi: seçilebiliyor ve masaüstü 160 Hz'de ayakta kalıyor, ama değişken yenilemenin kendisi başlamadı, çünkü
monitörün kendi Adaptive-Sync seçeneği kapalıydı. Bu paketle denenmedi: uzun uyku, tek monitör, RX 9060 XT. **Güncelleme:** RDNA4 Install -> Update, bir kez yeniden başlatın. Kernel sürücüsü (EFI klasöründeki) ve RDNA4FB değişiyor;
macOS RDNA4FB için bir kez daha izin isteyebilir (Sistem Ayarları -> Gizlilik ve Güvenlik): yeniden başlatmadan önce izin verin.

## 0.1.5 (2026-12-10)

**The desktop comes back after sleep again: a fault of 0.1.4 is fixed** (kernel 0.1.160; everything else is 0.1.4's). **If you
installed 0.1.4, update.** With 0.1.4 the desktop did not come back after a wake from sleep on the test Mac (RX 9070 XT, the 4K main
monitor at 160 Hz and a 1080p 165 Hz second monitor, both on DisplayPort); only a restart brought it back. 0.1.3 and earlier do not
have the fault. Cause: a step that 0.1.4's kernel added for the start-up with the 4K as the second display (it clears one bit,
HUBP_TTU_DISABLE, on the display pipes that are not in use) also ran in every wake. After it the card's power firmware gave no
answer to the driver's first request after the wake, and the driver then refused every change of the main monitor's rate, about
once a second. The step now runs only in the start-up it was written for. Why the power firmware goes silent is not known; what is
known is the comparison on that Mac: 0.1.3's kernel woke, 0.1.4's did not, and this one wakes with only that step changed. The step
is in the wake path of every card, so it ran wherever real sleep is on; whether a single monitor or an RX 9060 XT was hit is not
known. **Moving the 4K main monitor after a wake** (the optional `navi48-mainmove=1` of 0.1.4): the monitor stayed black on the new
DisplayPort output until a restart. The card's firmware prepares the link settings of every output at start-up, and after a wake
only the output in use gets them back; the move now checks the new output's settings and writes the missing ones before it brings
the link up. Run on that Mac with this kernel: one sleep and wake (both monitors back at 160 Hz and 165 Hz; the driver's resume took
about 11 seconds, as with 0.1.3's kernel), then one move of the 4K main monitor to another output (160 Hz there). Not tried: a long
sleep, more than one sleep in one boot, a single monitor, an RX 9060 XT. **Update:** RDNA4 Install -> Update, restart once. From
0.1.4 only the kernel driver changes (the one in the EFI folder); the two drivers macOS asks to allow are the same files as in 0.1.4.

**Türkçe:** **Uykudan sonra masaüstü yine geliyor: 0.1.4'ün bir hatası düzeltildi** (kernel 0.1.160; gerisi 0.1.4 ile aynı).
**0.1.4 kurduysanız güncelleyin.** 0.1.4 ile deneme Mac'inde (RX 9070 XT, 160 Hz'de 4K ana monitör ve 1080p 165 Hz ikinci monitör,
ikisi de DisplayPort) uykudan uyanınca masaüstü geri gelmiyordu; yalnızca yeniden başlatmak getiriyordu. 0.1.3 ve öncesinde bu hata
yok. Neden: 0.1.4'ün kernel sürücüsüne, 4K'nın ikinci ekran olduğu açılış için eklenen bir adım (kullanılmayan görüntü hatlarında tek
bir biti, HUBP_TTU_DISABLE'ı temizler) her uyanmada da çalışıyordu. Ondan sonra kartın güç yazılımı, sürücünün uyanma sonrasındaki
ilk isteğine yanıt vermiyor, sürücü de ana monitörün her hız değişimini, saniyede yaklaşık bir kez, reddediyordu. Adım artık yalnızca
yazıldığı açılışta çalışıyor. Güç yazılımının neden sustuğu bilinmiyor; bilinen, o Mac'teki karşılaştırma: 0.1.3'ün kernel'i uyandı,
0.1.4'ünki uyanmadı, bu sürüm yalnızca o adım değiştirilerek uyanıyor. Adım her kartın uyanma yolunda, yani gerçek uykunun açık
olduğu her yerde çalışıyordu; tek monitörlü bir kurulumun ya da bir RX 9060 XT'nin etkilenip etkilenmediği bilinmiyor. **Uyanmadan
sonra 4K ana monitörü taşımak** (0.1.4'ün isteğe bağlı `navi48-mainmove=1` özelliği): monitör yeni DisplayPort çıkışında yeniden
başlatana kadar siyah kalıyordu. Kartın ürün yazılımı her çıkışın bağlantı ayarlarını açılışta hazırlar; uyanmadan sonra bunlar
yalnızca kullanılan çıkışa geri yazılır. Taşıma artık bağlantıyı kurmadan önce yeni çıkışın ayarlarını denetliyor ve eksik olanları
yazıyor. O Mac'te bu kernel ile çalıştırıldı: bir uyku ve uyanma (iki monitör de 160 Hz ve 165 Hz'de geri geldi; sürücünün uyanması,
0.1.3'ün kernel'indeki gibi, yaklaşık 11 saniye sürdü), ardından 4K ana monitörün başka bir çıkışa bir kez taşınması (orada 160 Hz).
Denenmedi: uzun uyku, bir açılışta birden fazla uyku, tek monitör, RX 9060 XT. **Güncelleme:** RDNA4 Install -> Update, bir kez
yeniden başlatın. 0.1.4'ten yalnızca kernel sürücüsü değişiyor (EFI klasöründeki); macOS'un izin istediği iki sürücü 0.1.4'tekiyle
aynı dosyalar.

## 0.1.4 (2026-12-10)

**The 4K monitor keeps 120 / 144 / 160 Hz as the second display, a second DisplayPort monitor comes up beside any main monitor, and
cables can be moved while macOS runs** (RX 9070 / 9070 XT; kernel 0.1.159, RDNA4FB 0.0.61, application service). The card's firmware
makes the monitor on the first occupied DisplayPort output the main display. When that is another monitor, a 4K monitor of the
reference kind (preferred timing 3840 x 2160 at 533.25 MHz, for example the ASUS XG27UCS) on a later output now lists 120 / 144 / 160 Hz
there too, at every drawing size (0.1.3: 60 Hz); the rows come from the monitor's own EDID range. A second DisplayPort monitor beside a
main monitor other than the reference one comes up by itself, at its preferred timing (0.1.3 needed trial switches). Off:
`sudo nvram navi48-4k2=0` (the 4K stays at 60 Hz there) or `sudo nvram navi48-foreign2=0` (the main monitor alone, as in 0.1.3), then
restart. Real sleep is not available while the 4K is the second display. **Moving cables:** the second monitor can be moved to another
DisplayPort output while a video plays (before, a hardware-decoded video could leave every display change refused until a restart);
the 4K monitor unplugged and plugged into the same output comes back at its rate. **Optional, off by default:** moving the 4K **main**
monitor to another DisplayPort output while macOS runs: `sudo nvram navi48-mainmove=1`, restart; the picture is back at 160 Hz on the
new output about 9 seconds after the plug (off again: `sudo nvram -d navi48-mainmove`). Also: the 4K's rate change as the second display
shows the last frame instead of black (off: boot-arg `navi48-d2freeze=0`) and the second display starts black instead of colour bars.
**Applications opened right after the start-up get the card** (a 0.1.3 report: Logic Pro opened in the first 2.5 minutes had no
playhead): the application service gives the driver the previous boot's allow-list as soon as it starts (26 seconds after the start-up
on the test Mac; the full scan follows as before), and it no longer runs out of file descriptors on a Mac with many applications. Tested on one RX 9070 XT with an ASUS XG27UCS and a
1080p 165 Hz monitor; limits and what was not tried: [Known issues](docs/KNOWN_ISSUES.md).

**Türkçe:** **4K monitör ikinci ekranken de 120 / 144 / 160 Hz, her ana monitörün yanında ikinci DisplayPort monitör ve bilgisayar
çalışırken kablo değişimi** (RX 9070 / 9070 XT; kernel 0.1.159, RDNA4FB 0.0.61, uygulama hizmeti). Kartın ürün yazılımı, dolu olan ilk
DisplayPort çıkışındaki monitörü ana ekran yapar. O başka bir monitörse, sonraki bir çıkıştaki referans türü 4K monitör (tercihli
zamanlaması 3840 x 2160, 533,25 MHz; örnek: ASUS XG27UCS) artık orada da, her çizim boyutunda 120 / 144 / 160 Hz listeler (0.1.3: 60 Hz);
satırlar monitörün kendi EDID aralığından gelir. Referans monitör dışındaki bir ana monitörün yanındaki ikinci DisplayPort monitör
kendiliğinden, tercihli zamanlamasıyla açılır (0.1.3'te deneme anahtarları gerekiyordu). Kapatmak: `sudo nvram navi48-4k2=0` (4K orada
60 Hz'de kalır) ya da `sudo nvram navi48-foreign2=0` (0.1.3'teki gibi yalnız ana monitör), sonra yeniden başlatın. 4K ikinci ekranken
gerçek uyku yoktur. **Kablo değişimi:** ikinci monitör, video oynarken de başka bir DisplayPort çıkışına taşınabilir (önceden kartta
çözülen bir video, yeniden başlatana kadar her ekran değişikliğinin reddedilmesine yol açabiliyordu); 4K monitör çıkarılıp aynı çıkışa
takılınca hızına geri döner. **İsteğe bağlı, varsayılan kapalı:** 4K **ana** monitörü bilgisayar çalışırken başka bir DisplayPort
çıkışına taşımak: `sudo nvram navi48-mainmove=1`, yeniden başlatın; kablo takıldıktan yaklaşık 9 saniye sonra görüntü yeni çıkışta
160 Hz'de geri gelir (kapatmak: `sudo nvram -d navi48-mainmove`). Ayrıca: 4K ikinci ekranken hız değişiminde siyah yerine son kare
görünür (kapatmak: boot-arg `navi48-d2freeze=0`), ikinci ekran renk şeritleri yerine siyah açılır. **Açılıştan hemen sonra açılan
uygulamalar ekran kartını alır** (bir 0.1.3 bildirimi: ilk 2,5 dakikada açılan Logic Pro'da oynatma çizgisi yoktu): uygulama hizmeti,
başlar başlamaz önceki açılışın izin listesini sürücüye verir (deneme Mac'inde açılıştan 26 saniye sonra; tam tarama eskisi gibi
arkadan gelir) ve çok uygulamalı bir Mac'te artık dosya tanıtıcısı tükenmez. Bir RX 9070 XT'de ASUS XG27UCS ve 1080p 165 Hz monitörle denendi; sınırlar ve denenmeyenler:
[Bilinen sorunlar](docs/KNOWN_ISSUES.md).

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
