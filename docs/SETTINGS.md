# Settings guide

[← Back to the README](../README.md)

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
| **10-bit desktop** (SDR, smoother gradients) | Automatic since 0.10.6 on RX 9070 / 9070 XT: every DisplayPort monitor whose EDID and link carry 10 bits is switched to 10-bit right after login. An HDMI monitor on its own or as the third display stays at 8-bit. `Tools/depth` from the DMG lists every display, `depth 24` goes back to 8-bit and stops the automatic switch, `depth 30` turns both on again. |
| **Rotate the screen** 90 / 180 / 270 | System Settings -> Displays -> choose the monitor -> **Rotation**. Main display, and since 0.1.2 the second display (off for the second display: `sudo nvram navi48-rotate2=0`, then restart). |
| **Third display on HDMI** (0.1.2; RX 9070 / 9070 XT) | With a main and a second monitor on DisplayPort, a monitor on HDMI is lit as a third display: three displays are supported. The HDMI monitor is driven at 1920 x 1080, 60 Hz; with three displays the main display keeps its boot mode. Old behaviour (HDMI dark, main display at its full rate): `sudo nvram navi48-nohdmi3=1`, then restart. Undo: `sudo nvram -d navi48-nohdmi3`. |
| **4K monitor as the second display at 120 / 144 / 160 Hz** (0.1.4; RX 9070 / 9070 XT) | Nothing to set. At start-up the card makes the monitor on the first occupied DisplayPort output the main display. When that is another monitor, the 4K monitor (preferred timing 3840 x 2160 at 533.25 MHz, for example the ASUS XG27UCS) on a later output lists 120 / 144 / 160 Hz too: System Settings -> Displays -> the 4K monitor -> Refresh Rate. No real sleep in this layout. Swapping the two cables and restarting swaps which monitor is the main display. Off (the 4K stays at 60 Hz there): `sudo nvram navi48-4k2=0`, then restart. Undo: `sudo nvram -d navi48-4k2`. |
| **Non-reference 4K high-refresh DisplayPort DSC monitors** (0.1.6; opt-in, **off by default**; RX 9070 / 9070 XT) | Set boot-arg or NVRAM (`sudo nvram navi48-dp4k=1` or `=2`, then restart): `navi48-dp4k=1` (Tier 1: proven 720 MHz display clock envelope, up to 160 Hz where pixel clock < 1440 MHz) or `navi48-dp4k=2` (Tier 2: explicit 750 / 782 MHz display clock floor for 165 / 170 Hz + native Adaptive-Sync VRR, e.g. P275MV MAX 4K @ 170 Hz). Automatically promotes a GOP lower-resolution boot console to 4K60 on the same DisplayPort connector when needed. S3 system sleep is vetoed while `navi48-dp4k` is active (display sleep works normally). Off (default, reference monitor and legacy foreign paths unchanged): remove boot-arg / `sudo nvram -d navi48-dp4k` or set `navi48-dp4k=0`. Safe boot (`-x`) always forces it off. Not run on the project's test Mac (its monitor is the reference kind). If the screen stays black at every start with the switch set: "Reset NVRAM" in the OpenCore boot menu, or safe mode. Limits: [Known issues](KNOWN_ISSUES.md). |
| **Move the 4K main monitor to another DisplayPort output while macOS runs** (0.1.4; optional, **off by default**; RX 9070 / 9070 XT) | On: `sudo nvram navi48-mainmove=1`, then restart. With the 4K monitor as the main display at 120 / 144 / 160 Hz: pull its cable and plug it into a free DisplayPort output; the picture comes back at the same rate about 9 seconds after the plug. Do not touch the other monitor's cable at the same time. After a wake from sleep the move needs 0.1.5. Off: `sudo nvram -d navi48-mainmove`, then restart. Limits: [Known issues](KNOWN_ISSUES.md). |
| **Login screen** | comes up in 10-bit / HDR about 6 seconds after the login window appears; with HDR on the screen is black for about 2 seconds before that. |
| **10-bit off completely** | `sudo nvram rdna4-10bit=0`, then restart. |
| **HDR off completely** (the driver offers no HDR) | `sudo nvram rdna4-hdr=0`, then restart. Undo: `sudo nvram -d rdna4-hdr`. |
| **HDR on the second display** (0.1.1) | Same switch, per display. Its HDR picture is sent as 8 bit; after a refresh-rate change HDR comes back about 5 seconds later. Off for the second display only: `sudo nvram navi48-hdr2=0`, then restart. Undo: `sudo nvram -d navi48-hdr2`. |

**Tip:** a 4K monitor at "looks like 3008 x 1692" makes the desktop far heavier at 160 Hz (WindowServer draws 6016 x 3384 frames,
more than a 160 Hz frame has time for). If the desktop or HDR stutters, choose the default 4K size in System Settings -> Displays.

### Safari, fans, clocks

| What | How |
|---|---|
| **Safari on the card** (on by default since rc7l) | RDNA4 Settings -> "Safari on the card", or RDNA4 Control -> Video. Quit Safari and open it again. |
| **Fans** (Automatic / Quiet / Cool / always on) | RDNA4 Settings (in Applications -> RDNA4). Your own curve and the Zero RPM switch: **RDNA4 Control** (separate DMG on the Releases page) -> Fan. Takes effect after a restart. |
| **Busy boost** (Off / Smart / Always) | RDNA4 Control -> Overclocking, at once; see [Busy boost](INSTALL.md#busy-boost-speed-or-a-cooler-card-your-choice). |
| **Power limit, clocks, VRAM, voltage** (0.10.10) | RDNA4 Control 1.18.5 -> Overclocking, then Apply. The power limit applies at once, the rest after a restart. See below. |
| **Profiles for apps** (0.10.10) | RDNA4 Control -> the Profile button at the top left. See below. |

### Overclocking, undervolting and profiles (0.10.10)

Tested on one RX 9070 XT, not on an RX 9060 XT. If the driver does not find the card's own limits, these settings stay off.

- **What can be set:** the power limit (on our card 70 to 110 %), the highest GPU clock, the lowest GPU clock (300 to 2000 MHz), the
  highest VRAM clock (RX 9070 family) and a voltage up to 120 mV below stock. A voltage above stock is not possible.
- **Go in small steps.** A voltage too low or a clock too high can freeze the Mac, sometimes only after a while in a game. After a freeze, a
  forced power-off or a power cut the driver keeps the card at its stock values until you apply the settings again.
- **Back to stock by hand:** `sudo nvram navi48-tune=0:0`, then restart.
- **Profiles:** at most eight. Each has its own power limit, highest and lowest GPU clock and busy boost, and rules that say when it is used
  (an app runs, or is in front). The first profile in the list that fits wins; when none fits, Default is used. These settings change at
  once. Voltage, clock offset and VRAM clock are kept in every profile too, but the card takes them at a start only: choose under
  "Loaded at the next start" whose values it gets.
- **During a video** the profile changes and the video goes on when the main monitor is on DisplayPort above 60 Hz. At 60 Hz a change can
  wait until the video ends, and the readings pause while it plays.
- RDNA4 Control must be running (it can open at login). When it is closed, the card goes back to Default after about two minutes.

### RX 9060 XT sensors

Navi48Bringup 0.1.172 can publish RX 9060 XT readings in the accelerator's `PerformanceStatistics` dictionary.
The regular build defaults to off. The sensor trial DMG enables the `Navi48,N44SensorsDefault` property on the
Navi48Bringup personality. To override either default, run `sudo nvram navi48-n44sensors=1` to enable or
`sudo nvram navi48-n44sensors=0` to disable. Run `sudo nvram -d navi48-n44sensors` to restore the package default.
Restart after changing the setting.

After the desktop starts, run these commands twice a few seconds apart.

```sh
ioreg -r -c Navi48Bringup -d 1 -l | grep '"Navi48,N44Sensors"'
ioreg -r -c IOAccelerator -d 1 -l | grep '"PerformanceStatistics" ='
```

`published` and an increasing sample number indicate successful SMU transfers. Check `Core Clock(MHz)`,
`Memory Clock(MHz)`, `Temperature(C)`, `Fan Speed(RPM)`, `Device Utilization %` and `Total Power(W)`.
`Memory Clock(MHz)` is the firmware's scaled memory clock. `UCLK(MHz)` is the controller clock.
`vramUsedBytes` and `vramFreeBytes` cover both driver allocation pools. A stopped fan reports zero RPM.
The firmware reader uses the SMU 14 reference layout on PMFW 0x664700, interface 0x33. Additional temperatures,
voltages, currents in raw units, clocks, load, PCIe and throttling fields depend on the board and firmware.
`partial` means a transfer was skipped or rejected. Readings expire after 2.5 seconds of contention.
Persistent transfer or layout errors stop SMU sampling until restart. The accelerator also reads temperature and RPM directly.

The `n44sensors2` DMG includes `SMCNavi48GPU.kext` 1.2.0. Choose **RDNA4 Install → Update** and check that the
plan lists the plugin after VirtualSMC in OpenCore. Restart and run the following command.

```sh
ioreg -r -c SMCNavi48GPU -d 1 -l | grep -E '"(SMCRegistered|TG0d|TG1d)"'
```

`SMCRegistered = Yes` indicates that VirtualSMC accepted the plugin. On MacPro7,1, iStat Menus can show the hot
spot (`TG0d`) as GPU 1 and the memory (`TG1d`) as GPU 2. Both temperatures come from the same RX 9060 XT.
Edge temperature is also available on `TG0P` and `TG0p`. To disable synchronization, set `Enabled` to `false`
on `SMCNavi48GPU.kext` in OpenCore's `Kernel → Add` and restart. Set it back to `true` to re-enable it.

### Sound through a monitor (optional, HDMI since 0.10.6, DisplayPort since 0.10.7)

Off by default, RX 9070 / 9070 XT. With `Navi48Bringup` 0.1.219 and `Navi48Audio` 0.3.0, each audio-capable monitor appears directly as its own sound output
in macOS System Settings → Sound and Control Center (48 kHz, stereo) across **main / single DisplayPort**, **second DisplayPort**, and **single, dual, or triple HDMI**.
If two monitors share the same EDID name, they are disambiguated with their port and encoder number (for example `(DP 1)` / `(DP 3)` or `(HDMI 4)`).
Only one monitor carries an active audio stream at a time; switching outputs in macOS re-routes audio lazily on demand (simultaneous playback to two monitors returns busy).
Automatic initial priority order is: **third HDMI → second HDMI → second DisplayPort → main display** (DisplayPort or HDMI).
The sound pauses for a few seconds when that display changes its refresh rate.

To choose the output display:
- Pick any audio-capable monitor directly in **macOS Control Center → Sound** or **System Settings → Sound**.
- Or in **RDNA4 Control → Video → Monitor Sound**, pick **Auto** or any detected DisplayPort/HDMI display and click **Apply** to switch the default route immediately without restarting.
- Or from Terminal: `sudo nvram navi48-audio-target=<0..3>` to force an encoder, or `sudo nvram -d navi48-audio-target` (or `auto` / `-1`) for automatic priority.

The folder `Monitor Sound (optional)` on the release DMG has the kext, a script and a README. Copy it to the Desktop, run `zsh monitor-sound.sh on` in it, allow
the kext in Privacy & Security if macOS asks, and restart. Check status with `zsh monitor-sound.sh status`. Off: `zsh monitor-sound.sh off` (also clears
`navi48-audio-target`). The script also sets NVRAM `navi48-hdmi3audio=1`, which brings up a second or third display on HDMI in HDMI mode instead of DVI mode.
Tested with one monitor of each kind. On an RX 9060 XT it is experimental and has not been tried.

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
| A second DisplayPort monitor beside a main monitor other than the reference one comes up by itself (0.1.4) | `sudo nvram navi48-foreign2=0` (the main monitor alone, as in 0.1.3); `sudo nvram navi48-foreign-pref=0` (the second monitor at 1920 x 1080, 60 Hz only); `sudo nvram navi48-foreign-clk=0` (no display-clock step at start-up); restart. Undo: `sudo nvram -d <name>` |
| 4K monitor as the second display lists 120 / 144 / 160 Hz (0.1.4) | `sudo nvram navi48-4k2=0`, restart |
| Second display lists scaled (HiDPI) drawing sizes (0.1.4) | `sudo nvram navi48-dp2hidpi=0`, restart |
| Last frame instead of black while the 4K second display changes its rate (0.1.4) | boot-arg `navi48-d2freeze=0` |
| Second display starts black instead of colour bars (0.1.4) | boot-arg `navi48-d2bars=1` |

**A part of a window can be missing for a moment.** The first time an app needs a shader, it is translated for the card, and what it draws
is left out until then (up to 0.10.5 it was drawn pink). The result is saved in `/private/var/tmp/n48m-spv`, so it does not happen again
for the same app / view. It is not a fault and needs no action.

> **Türkçe - Ayarlar rehberi:** hepsi isteğe bağlı; sürücü bunlara dokunmadan da çalışır. Komutlar **Terminal**'e yazılır.
> - **HDR aç / kapat** (RX 9070 / 9070 XT; HDR10 bildiren her DisplayPort monitör: ana ekran ve 0.1.1'den beri ikinci ekran; HDMI'da henüz yok; varsayılan açık):
>   Sistem Ayarları -> Ekranlar -> monitörü seçin -> **Yüksek Dinamik Aralık**. Video oynarken de çalışır.
> - **İkinci ekranda HDR** (0.1.1): aynı anahtar, ekran başına. Görüntü 8 bit gönderilir; yenileme hızı değişince HDR ~5 sn sonra geri gelir.
>   Yalnızca ikinci ekran için kapatmak: `sudo nvram navi48-hdr2=0`, yeniden başlatın (geri almak: `sudo nvram -d navi48-hdr2`).
> - **HDR renkleri daha canlı:** `mkdir -p /Users/Shared/RDNA4 && echo "110 108" > /Users/Shared/RDNA4/hdr-vivid`. İlk sayı
>   **doygunluk**, ikincisi **parlaklık** (yüzde; doygunluk 50-200, parlaklık 70-200; `100 100` = macOS'un çizdiği gibi).
>   2 saniyede etkili olur, yeniden başlatma gerekmez. Normale dönmek: `rm /Users/Shared/RDNA4/hdr-vivid`.
> - **10 bit masaüstü:** 0.10.6'dan beri RX 9070 / 9070 XT'de otomatik: kendisi ve bağlantısı 10 bit taşıyan her DisplayPort monitör,
>   girişten hemen sonra 10 bite geçer. Tek başına veya üçüncü ekran olarak HDMI'daki monitör 8 bit kalır. DMG'deki `Tools/depth` ekranları
>   listeler; `depth 24` 8 bite döner ve otomatiği kapatır, `depth 30` ikisini de geri açar.
> - **Ekranı döndürmek** 90 / 180 / 270: Sistem Ayarları -> Ekranlar -> monitör -> **Döndürme**. Ana ekran ve 0.1.2'den beri ikinci ekran (ikinci ekran için kapatmak: `sudo nvram navi48-rotate2=0`, yeniden başlatın).
> - **HDMI'da üçüncü ekran** (0.1.2; RX 9070 / 9070 XT): DisplayPort'ta ana + ikinci monitör varken HDMI'daki monitör üçüncü ekran olarak açılır: üç ekran desteklenir. HDMI monitör 1920 x 1080, 60 Hz ile sürülür; üç ekranda ana ekran açılıştaki modunda kalır. Eski davranış (HDMI karanlık, ana ekran tam hızında): `sudo nvram navi48-nohdmi3=1`, yeniden başlatın.
> - **4K monitör ikinci ekranken 120 / 144 / 160 Hz** (0.1.4; RX 9070 / 9070 XT): ayar gerekmez. Kart açılışta, dolu olan ilk DisplayPort çıkışındaki monitörü ana ekran yapar; o başka bir monitörse sonraki çıkıştaki 4K monitör de 120 / 144 / 160 Hz listeler (Sistem Ayarları -> Ekranlar -> 4K monitör -> Yenileme Hızı). Bu düzende gerçek uyku yoktur. İki kablonun yerini değiştirip yeniden başlatmak ana ekranı değiştirir. Kapatmak: `sudo nvram navi48-4k2=0`, yeniden başlatın (geri almak: `sudo nvram -d navi48-4k2`).
> - **4K ana monitörü bilgisayar çalışırken başka bir DisplayPort çıkışına taşımak** (0.1.4; isteğe bağlı, **varsayılan kapalı**): açmak için `sudo nvram navi48-mainmove=1`, yeniden başlatın. 4K ana ekran 120 / 144 / 160 Hz'deyken kablosunu çıkarıp boş bir DisplayPort çıkışına takın; görüntü yaklaşık 9 saniye sonra aynı hızda geri gelir. Aynı anda öbür monitörün kablosuna dokunmayın. Kapatmak: `sudo nvram -d navi48-mainmove`, yeniden başlatın. Sınırlar: [Bilinen sorunlar](KNOWN_ISSUES.md).
> - **Giriş ekranı** giriş penceresinden ~6 sn sonra 10 bit / HDR olur; HDR açıksa ekran ondan önce yaklaşık 2 sn siyah kalır.
> - **10 biti tamamen kapatmak:** `sudo nvram rdna4-10bit=0`; **HDR'yi tamamen kapatmak:** `sudo nvram rdna4-hdr=0` (geri almak:
>   `sudo nvram -d rdna4-hdr`); ikisinden sonra yeniden başlatın.
> - **İpucu:** 4K monitör "3008 x 1692 gibi görünür" ayarında masaüstü 160 Hz'de çok ağırlaşır; takılma olursa Ekranlar'dan
>   varsayılan 4K boyutunu seçin.
> - **Safari ekran kartında** (rc7l'den beri varsayılan açık): RDNA4 Settings -> "Safari on the card" ya da RDNA4 Control -> Video.
> - **Fanlar:** RDNA4 Settings (Uygulamalar -> RDNA4); kendi eğriniz ve Zero RPM için **RDNA4 Control** -> Fan; yeniden başlatınca etkili olur.
> - **Hız aşırtma, voltaj düşürme ve profiller** (0.10.10; bir RX 9070 XT'de denendi): **RDNA4 Control 1.18.5** -> Overclocking, sonra Apply. Güç sınırı hemen,
>   hızlar, VRAM ve voltaj yeniden başlatınca geçerli olur. Küçük adımlarla gidin: fazla düşük voltaj ya da fazla yüksek hız Mac'i dondurabilir.
>   Donmadan sonra kart kendiliğinden fabrika değerleriyle açılır. Elle geri almak: `sudo nvram navi48-tune=0:0`, yeniden başlatın.
>   Profiller sol üstteki Profile düğmesinde: uygulama açılınca güç sınırı, GPU hızı ve busy boost kendiliğinden değişir. RDNA4 Control açık kalmalıdır.
> - **Monitörden ses (isteğe bağlı):** varsayılan kapalı (RX 9070 / 9070 XT). `Navi48Bringup` 0.1.219 ve `Navi48Audio` 0.3.0 ile
>   **ana / tek DisplayPort**, **ikinci DisplayPort** ve **tek, çift ya da üçlü HDMI** üzerindeki ses destekli her monitör doğrudan macOS Ses ayarlarında ve Denetim Merkezi'nde
>   kendi ses çıkışı olarak görünür (48 kHz, stereo; aynı ada sahip ekranlar port/kodlayıcı numarasıyla ayrılır). Aynı anda tek etkin ses akışı taşınır; macOS'ta çıkış değiştirince
>   yönlendirme anında taşınır (iki ekrana eşzamanlı oynatma meşgul döner). Otomatik başlangıç öncelik sırası: **üçüncü HDMI → ikinci HDMI → ikinci DisplayPort → ana ekran** (DP ya da HDMI).
>   Çıkışı doğrudan **Denetim Merkezi → Ses** bölümünden seçebilir ya da **RDNA4 Control → Video → Monitör Sesi** bölümünden varsayılan çıkışı yeniden başlatmadan değiştirebilirsiniz
>   (Terminal: `sudo nvram navi48-audio-target=<0..3>` ya da `sudo nvram -d navi48-audio-target`). DMG'deki `Monitor Sound (optional)` klasöründe
>   `zsh monitor-sound.sh on` / `status` / `off` (`on`, ikinci/üçüncü HDMI ekran için `navi48-hdmi3audio=1` ayarını da yapar; `off`, `navi48-audio-target` kaydını da siler).
> - **Sorun olursa** yeni düzeltmeleri kapatan anahtarlar (yukarıdaki tablo): boot-arg olanlar `EFI/OC/config.plist` -> NVRAM -> Add ->
>   `7C436110-AB2A-4BBB-A880-FE41995C9F82` -> `boot-args` satırının sonuna boşlukla eklenir, kaydedilip yeniden başlatılır; dosya
>   olanlar `touch /private/tmp/<ad>` ile açılır, uygulama yeniden açılınca etkili olur, yeniden başlatınca kendiliğinden gider.
>   Her durumda **RDNA4 Report** (zip) gönderin.
>
> **Pencerenin bir kısmı bir an eksik olabilir.** Bir shader ilk kez gerektiğinde kart için çevrilir; hazır olana kadar çizeceği kısım
> boş kalır (0.10.5'e kadar pembe çiziliyordu). Sonuç `/private/var/tmp/n48m-spv` içine kaydedilir, aynı uygulama / görünümde
> tekrarlanmaz. Hata değildir, bir şey yapmanız gerekmez.

> **中文 - 设置指南：** 以下全部可选；不做任何更改驱动也能正常工作。命令在 **终端**（应用程序 -> 实用工具）中输入。
> - **开 / 关 HDR**（RX 9070 / 9070 XT；所有声明 HDR10 的 DisplayPort 显示器：主屏，以及自 0.1.1 起的副屏；HDMI 暂不支持；默认开启）：
>   系统设置 -> 显示器 -> 选择显示器 -> **高动态范围**。播放视频时也可切换。
> - **副屏 HDR**（0.1.1）：同一个开关，每台显示器单独设置。画面以 8 位发送；更改刷新率后 HDR 约 5 秒后恢复。
>   仅关闭副屏 HDR：`sudo nvram navi48-hdr2=0`，然后重启（恢复：`sudo nvram -d navi48-hdr2`）。
> - **HDR 色彩更鲜艳：** `mkdir -p /Users/Shared/RDNA4 && echo "110 108" > /Users/Shared/RDNA4/hdr-vivid`。第一个数是
>   **饱和度**，第二个是**亮度**（百分比；饱和度 50-200，亮度 70-200；`100 100` = 与 macOS 原样一致）。2 秒内生效，无需重启。
>   恢复：`rm /Users/Shared/RDNA4/hdr-vivid`。
> - **10 位桌面：** 自 0.10.6 起在 RX 9070 / 9070 XT 上自动启用：EDID 和连接都支持 10 位的 DisplayPort 显示器会在登录后立即切换到 10 位。
>   单独连接或作为第三台显示器的 HDMI 显示器保持 8 位。DMG 中的 `Tools/depth` 列出所有显示器；`depth 24` 恢复 8 位并停止自动切换，`depth 30` 重新启用。
> - **旋转屏幕** 90 / 180 / 270：系统设置 -> 显示器 -> 选择显示器 -> **旋转**。主屏，以及自 0.1.2 起的副屏（仅关闭副屏旋转：`sudo nvram navi48-rotate2=0`，然后重启）。
> - **HDMI 上的第三台显示器**（0.1.2；RX 9070 / 9070 XT）：DisplayPort 上已有主屏和副屏时，HDMI 上的显示器会作为第三台显示器点亮：支持三台显示器。HDMI 显示器以 1920 x 1080、60 Hz 驱动；三屏时主屏保持开机时的模式。恢复旧行为（HDMI 不亮，主屏用满刷新率）：`sudo nvram navi48-nohdmi3=1`，然后重启。
> - **4K 显示器作为副屏时的 120 / 144 / 160 Hz**（0.1.4；RX 9070 / 9070 XT）：无需设置。开机时显卡把第一个接有显示器的 DisplayPort 接口上的显示器作为主屏；若那是另一台显示器，后面接口上的 4K 显示器也会列出 120 / 144 / 160 Hz（系统设置 -> 显示器 -> 4K 显示器 -> 刷新率）。此布局下没有真正的睡眠。关闭：`sudo nvram navi48-4k2=0`，然后重启（恢复：`sudo nvram -d navi48-4k2`）。
> - **macOS 运行时把 4K 主屏换到另一个 DisplayPort 接口**（0.1.4；可选，**默认关闭**）：开启：`sudo nvram navi48-mainmove=1`，然后重启。4K 主屏处于 120 / 144 / 160 Hz 时，拔下线缆并插入空闲的 DisplayPort 接口，约 9 秒后画面以原刷新率恢复。请勿同时移动另一台显示器的线缆。关闭：`sudo nvram -d navi48-mainmove`，然后重启。限制见 [Known issues](KNOWN_ISSUES.md)。
> - **登录界面**在登录窗口出现约 6 秒后进入 10 位 / HDR。
> - **完全关闭 10 位：** `sudo nvram rdna4-10bit=0`；**完全关闭 HDR：** `sudo nvram rdna4-hdr=0`（恢复：`sudo nvram -d rdna4-hdr`）；
>   之后重启。
> - **提示：** 4K 显示器设为"看起来像 3008 x 1692"时，160 Hz 下桌面负担大得多；如有卡顿，请在显示器设置中选择默认 4K 尺寸。
> - **Safari 使用显卡**（自 rc7l 起默认开启）：RDNA4 Settings -> "Safari on the card"，或 RDNA4 Control -> Video。
> - **风扇：** RDNA4 Settings（应用程序 -> RDNA4）；自定义曲线和 Zero RPM 用 **RDNA4 Control** -> Fan；重启后生效。
> - **超频、降压和配置文件**（0.10.10；在一台 RX 9070 XT 上测试过）：**RDNA4 Control 1.18.5** -> Overclocking，然后点 Apply。功耗上限立即生效，
>   频率、显存和电压在重启后生效。请小步调整：电压过低或频率过高会使 Mac 死机。死机后显卡会自动以出厂值启动。
>   手动恢复：`sudo nvram navi48-tune=0:0`，然后重启。配置文件在左上角的 Profile 按钮中：应用启动时，功耗上限、GPU 频率和 busy boost
>   会自动切换。RDNA4 Control 必须保持运行。
> - **RX 9060 XT 传感器**　传感器测试镜像默认开启。执行 `sudo nvram navi48-n44sensors=0` 关闭，设为 `1` 开启，执行 `sudo nvram -d navi48-n44sensors` 恢复安装包默认值。修改后重启。查看 [IORegistry 验证命令](#rx-9060-xt-sensors)。
> - **iStat Menus 温度同步**　`n44sensors2` 安装包为启用 VirtualSMC 的 RX 9060 XT 添加 `SMCNavi48GPU.kext`。MacPro7,1 的“显卡 1”对应热点，“显卡 2”对应同一张卡的显存温度。要单独停用同步，在 OpenCore 的 `Kernel → Add` 中关闭此插件并重启。
> - **出现问题时**可关闭新修复的开关（见上表）：boot-arg 类在 `EFI/OC/config.plist` -> NVRAM -> Add ->
>   `7C436110-AB2A-4BBB-A880-FE41995C9F82` -> `boot-args` 末尾加一个空格后添加，保存并重启；文件类用 `touch /private/tmp/<名称>`
>   开启，重新打开应用后生效，重启后自动消失。无论如何请发送 **RDNA4 Report**（zip）。
>
> **窗口的一部分可能短暂缺失。** 着色器第一次被使用时需要为显卡转换，转换完成前相应内容不绘制（0.10.5 及更早版本显示为粉色）。
> 结果保存在 `/private/var/tmp/n48m-spv`，同一应用 / 画面以后不会再出现。
> 这不是故障，无需任何操作。

### AV1 hardware decoding (YouTube, Safari, Edge)

Kernel driver 0.1.91 decodes AV1 on the RX 9070 XT's video engine (VCN 5.0): 8-bit and 10-bit, film grain, up to 4096x2304.
macOS sees it through our VideoToolbox plug-in `Navi48AV1Decoder.bundle` (0.2.1) in `/System/Library/Video/Plug-Ins`, so every
app that asks VideoToolbox for AV1 gets the card. The same plug-in carries a second decoder for **VP9** (profile 0 / 2, 8- and
10-bit): with the plug-in installed macOS prefers it. Without it Safari decodes VP9 on the card too, through Apple's own VP9 decoder and
our video driver `Navi48VADriver` (measured on 22 Dec 2026, see below).

**Safari decodes AV1, VP9 (YouTube live included) and H.264 / HEVC on the card with nothing extra.** Since rc7l, drawing and
H.264 / HEVC need nothing on the system volume, and neither does VP9 (22 Dec 2026, RX 9070 XT, macOS 26.7.5, `authenticated-root`
enabled, no plug-in: YouTube 3840x2160 8-bit VP9 at 30 fps, hardware decoder, no dropped frames, Safari's GPU process 1-2 % CPU).
Only **AV1** needs `authenticated-root` disabled (see below). 10-bit VP9 was not measured without the plug-in.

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

**AV1 is optional and not recommended for most people: it needs `authenticated-root` disabled.** The plug-in must live in `/System/Library/Video/Plug-Ins` on the
system volume (macOS loads third-party video decoders only from there), and macOS lets anything be written there only while
`authenticated-root` is disabled: macOS then no longer checks its own system files at start. The installer never changes this setting
and since 0.10.6 never adds the plug-in by itself; Macs that already have it keep it and get its updates. How to add it by hand:
[README-INSTALL](../installer/README-INSTALL.md#optional-av1-hardware-decode-system-volume-not-recommended). Without it
AV1 videos are decoded in software; VP9, H.264 and HEVC stay on the card, in Safari too.

- **Safari:** nothing to do. YouTube sends Safari AV1 (or VP9) and Safari plays it on the card; H.264 / HEVC too.
- **Edge / Chrome:** nothing to do, no extension is needed. YouTube picks the format itself and the card decodes both (Edge 158
  with an empty profile, 10 Dec 2026: AV1 up to 1080p, VP9 at 1440p). The Tampermonkey script of earlier releases is not needed
  any more; it stays as an optional tool ([tools/youtube-av1](../tools/youtube-av1/README.md): AV1 at the larger sizes too).
- **YouTube live streams** are decoded on the card as well: in the same check two live streams came as AV1 up to 1080p and as
  VP9 at 1440p.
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
> %62-100'den ~%4'e; 4K60 H.264 ~%4 CPU. Bu koruma kapalıyken macOS kendi sistem dosyalarını
> açılışta denetlemez, bu yüzden önerilmez. Kurulum programı ayarı değiştirmez ve 0.10.6'dan beri eklentiyi kendiliğinden kurmaz. Açıksa AV1 işlemcide çözülür ve Safari
> VP9'u eklenti olmadan da kartta çözer (22 Aralık 2026, RX 9070 XT, macOS 26.7.5: YouTube 4K 8-bit VP9, kaçan kare yok, %1-2 CPU); çizim ve H.264 / HEVC de kartta. Edge / Chrome'da eklenti şart değildir: biçimi YouTube seçer (boş profilli Edge 158'de 1080p'ye kadar AV1, 1440p'de VP9), kart ikisini de çözer; önceki sürümlerdeki Tampermonkey betiği artık gerekmez,
> isteğe bağlı bir araç olarak durur ([tools/youtube-av1](../tools/youtube-av1/README.md)). YouTube canlı yayınları da kartta çözülür
> (aynı denemede 1080p'ye kadar AV1, 1440p'de VP9). Kontrol: videoda sağ tık -> Stats for nerds -> `av01` / `vp09`. AV1'de 12-bit,
> 4:4:4 ve superres, VP9'da profil 1 / 3 ve 12-bit işlemcide çözülür. Geri almak için RDNA4 Uninstall.
