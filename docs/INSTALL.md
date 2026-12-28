# Install and first start

[← Back to the README](../README.md)

## Install (users)

Download the DMG from **Releases**, open it, open **RDNA4 Install** and follow
[installer/README-INSTALL.md](../installer/README-INSTALL.md). In short: back up your EFI folder to a USB stick, open the app
(first time: right-click -> Open), read the list of changes, click **Install**, type your password into macOS's own dialog,
click **Allow** once in Privacy & Security, restart. Settings, report and uninstall: Applications -> RDNA4.

The installer edits your OpenCore `config.plist` (backed up first), adds the kexts and boot-args, creates a signing key that
never leaves your Mac, and adds an OpenCore boot-menu entry that puts your old settings back.

**Manual install (no installer).** Prefer to do it yourself? Every step the installer takes is written out in
[installer/README-INSTALL.md -> Manual install](../installer/README-INSTALL.md#manual-install-for-experts): which kexts go into
`EFI/OC/Kexts` and in which `Kernel -> Add` order, which boot-args, the SIP setting, which files go into `/Library` and
`/usr/local/navi48`, the NVRAM switches, and how to undo it all. The installer is only a convenience; it does not build or replace
your EFI.

> **Türkçe:** Kurulum programını kullanmak istemiyorsanız her adım elle nasıl yapılır,
> [installer/README-INSTALL.md -> Manual install](../installer/README-INSTALL.md#manual-install-for-experts) bölümünde yazıyor
> (EFI'ye hangi kext'ler, `config.plist`'e hangi girdiler, `/Library`'ye hangi dosyalar, nasıl geri alınır).

### Busy boost: speed or a cooler card (your choice)

The installer turns **busy boost** ON. While any application keeps the GPU busy (at least 12 ms in every 100 ms), the card does
not drop into its rest state and the graphics clock stays at the top. Choose what you prefer:

| | Busy boost ON (default) | Busy boost OFF |
|---|---|---|
| Geekbench Metal / game FPS | highest | a little lower in heavy games |
| Browser video, window drawing (RX 9070 XT, 4K 160 Hz) | ~120-135 W, ~3300 MHz, hot spot 64-68 C | ~55 W, hot spot ~50-57 C, fan at its minimum |
| Truly idle desktop | ~50-60 W | ~50-60 W (the same) |

**Smart (from 0.10.10 on, recommended):** games and heavy programs keep the card at full clock as with ON; browsers, video and
window drawing leave it as with OFF.

Switch it in **RDNA4 Control** (Overclocking -> Busy boost; from version 1.18.5 on it applies at once) or in Terminal, then restart:

```bash
sudo nvram navi48-boost=0   # OFF: cooler and quieter
sudo nvram navi48-boost=2   # ON: highest performance (installer default)
sudo nvram navi48-boost=3   # Smart: games and heavy programs only (0.10.10)
```

Use `0` to turn it off, not `nvram -d`: on some machines a deleted key comes back after a restart.

> **Türkçe:** Kurulum "busy boost"u **açık** bırakır: bir uygulama kartı kullandığı sürece saat en yüksekte kalır. En yüksek puan ve
> FPS'i verir, ama tarayıcıda video izlerken bile kart ~120-135 W çeker ve ısınır. Kapalıyken aynı işlerde ~55 W ve ~50-57 °C,
> fan sessiz; ağır oyunlarda FPS biraz düşebilir. 0.10.10 ile gelen **Smart** yalnızca oyunlarda ve
> ağır programlarda açılır; önerilen budur. RDNA4 Control'dan (Overclocking -> Busy boost, hemen geçerli olur) ya da yukarıdaki
> komutla değiştirip yeniden başlatın: `0` = kapalı, `2` = açık, `3` = Smart.


## Good to know before you start

**1. The first boot after installing: wait about 3 minutes before you open apps.**
The driver gives the GPU only to applications on its allow-list. On the very first boot after the install that list reaches the driver
about 2-3 minutes after the desktop appears. An app opened before that (a login item, or an app macOS reopens by itself, such as
Premiere Pro, Steam or a browser) starts **without the GPU**: white or empty windows, a "GPU not supported" warning, or the app closes.
**Fix: quit it (Cmd+Q) and open it again.** From the second boot on, the apps already installed get the GPU from the first second, and
an app you install later is added within about 30 seconds. The same one-time wait happens once after a boot that did not finish
cleanly (power cut, forced restart).

**2. Video in the browsers: nothing to install.**
Since rc6a the card decodes **AV1** in hardware (with `authenticated-root` disabled, see
[AV1 hardware decoding](SETTINGS.md#av1-hardware-decoding-youtube-safari-edge)); **H.264, HEVC and VP9** are decoded on the card either way.
- **Safari:** nothing to do. It plays YouTube's AV1 (and VP9, live streams included) on the card by itself.
- **Edge, Chrome, Brave, Opera:** nothing to do, no extension is needed. YouTube picks the format itself and the card decodes both:
  Edge 158 with an empty profile got AV1 up to 1080p and VP9 at 1440p (10 Dec 2026, RX 9070 XT), each decoded on the card.
  The Tampermonkey script of earlier releases is not needed any more; it stays in the repository as an optional tool
  ([tools/youtube-av1](../tools/youtube-av1/README.md): AV1 at the larger sizes too).
- **Firefox:** decodes AV1 on the CPU; set `media.av1.enabled` to `false` in `about:config` so YouTube sends it VP9.

"Stats for nerds" (right-click the video) shows the format a video came in: `av01` or `vp09`. Live streams are decoded on the
card as well: in the same check two YouTube live streams came as AV1 up to 1080p and as VP9 at 1440p.

**3. Sleep (RX 9070 / 9070 XT): wake with the POWER BUTTON.** Apple menu > Sleep really puts the Mac to sleep, as often as you
like (rc5c). **Press the power button once (short) to wake it; mouse and keyboard do not wake it.** Both monitors and 160 Hz
come back after about 10 seconds. If a wake ever ends with black screens, hold the power button to restart: that one next boot
keeps the Mac awake, the boot after it sleeps again. Only one real sleep per boot: `sudo nvram navi48-s3one=1`. Turn sleep off
with `sudo nvram navi48-s3=0` (restart), back on with `sudo nvram navi48-s3=2`. RX 9060 XT: sleep works since 0.1.0 (off by default; on: `sudo nvram navi48-s3=2 navi48-s3foreign=1`, restart).
**Real sleep needs the monitor it was written for** (the 3840 x 2160 reference monitor as the main display). With any other main
monitor the driver cannot light the display again after a sleep, so from rc6z on it does not let the Mac sleep there: Apple menu >
Sleep turns the displays off, the Mac stays awake, a key or the mouse brings the picture back (before rc6z: black screen after the
wake). From 0.1.0 `sudo nvram navi48-s3foreign=1` allows real sleep there too (DisplayPort main monitor, HBR2 x 4).

**4. An app closes at once, or says that the Mac has no Metal / OpenGL: its folder was not searched.** The driver gives the GPU only to
applications it finds: in Applications, Desktop, Downloads, Steam's games, X-Plane's own folder and the top of other disks. An application inside
another folder is refused, and one that needs OpenGL or Metal can crash the moment it starts (X-Plane 12 did, before its folder was searched).
**Fix: add it by its process name (as in Activity Monitor), wait about 30 seconds and open it again.** No restart; the entry survives updates.

```bash
sudo /usr/local/navi48/python/bin/python3 -I -B /usr/local/navi48/apps/apps2.py --allow "X-Plane"
```

### Türkçe: Başlamadan önce bilinmesi gerekenler

**1. Kurulumdan sonraki ilk açılışta uygulamaları açmadan önce yaklaşık 3 dakika bekleyin.** Sürücü GPU'yu yalnızca izin listesindeki
uygulamalara verir. Kurulumdan sonraki ilk açılışta bu liste, masaüstü geldikten 2-3 dakika sonra sürücüye ulaşır. Bundan önce açılan
bir uygulama (oturumla açılanlar ya da macOS'un kendiliğinden yeniden açtığı Premiere Pro, Steam, tarayıcı gibi) **GPU'suz** başlar:
beyaz/boş pencere, "GPU desteklenmiyor" uyarısı ya da kapanma. **Çözüm: uygulamayı kapatıp (Cmd+Q) yeniden açın.** İkinci açılıştan
itibaren kurulu uygulamalar ilk saniyeden GPU alır; sonradan kurduğunuz bir uygulama da yaklaşık 30 saniye içinde listeye eklenir.
Düzgün kapanmayan bir açılıştan sonra (elektrik kesintisi, zorla yeniden başlatma) bu bekleme bir kez daha olur.

**2. Tarayıcılarda video: kurulacak bir şey yok.** rc6a'dan beri kart **AV1**'i donanımda çözer
(`authenticated-root` kapalıyken, bkz. [AV1 hardware decoding](SETTINGS.md#av1-hardware-decoding-youtube-safari-edge)); **H.264, HEVC ve VP9**
her durumda kartta çözülür.
- **Safari:** hiçbir şey gerekmez; YouTube'un AV1'ini (ve canlı yayınlar dahil VP9'u) kendiliğinden kartta oynatır.
- **Edge, Chrome, Brave, Opera:** hiçbir şey gerekmez, eklenti şart değildir. Biçimi YouTube kendisi seçer, kart ikisini de çözer:
  boş profilli Edge 158'e 1080p'ye kadar AV1, 1440p'de VP9 geldi (10 Aralık 2026, RX 9070 XT); ikisi de kartta çözüldü.
  Önceki sürümlerdeki Tampermonkey betiği artık gerekmez; isteğe bağlı bir araç olarak depoda durur
  ([tools/youtube-av1](../tools/youtube-av1/README.md): büyük boyutlarda da AV1).
- **Firefox:** AV1'i işlemcide çözer; `about:config` sayfasında `media.av1.enabled` değerini `false` yapın, YouTube VP9 göndersin.

Videoya sağ tıklayıp "İstatistikler"de videonun hangi biçimde geldiğini görürsünüz: `av01` ya da `vp09`. Canlı yayınlar da kartta
çözülür: aynı denemede iki YouTube canlı yayını 1080p'ye kadar AV1, 1440p'de VP9 olarak geldi.

**3. Uyku (RX 9070 / 9070 XT): GÜÇ TUŞUYLA uyandırın.** Apple menüsü > Uyut Mac'i gerçekten uyutur, istediğiniz kadar (rc5c).
**Uyandırmak için güç tuşuna bir kez kısa basın; fare ve klavye uyandırmaz.** İki monitör ve 160 Hz yaklaşık 10 saniyede geri gelir.
Bir uyanma kara ekranla biterse güç tuşuna basılı tutup yeniden başlatın: sonraki tek açılış Mac'i uyutmaz, ondan sonraki yine
uyutur. Açılış başına tek gerçek uyku: `sudo nvram navi48-s3one=1`. Uykuyu kapatmak: `sudo nvram navi48-s3=0` (yeniden başlatın),
açmak: `sudo nvram navi48-s3=2`. RX 9060 XT: uyku 0.1.0'dan beri çalışıyor (varsayılan kapalı; açmak: `sudo nvram navi48-s3=2 navi48-s3foreign=1`, yeniden başlatın).
**Gerçek uyku, yazıldığı monitörü ister** (ana ekran olarak 3840 x 2160 başvuru monitörü). Başka bir ana monitörde sürücü uykudan
sonra ekranı yeniden yakamıyor; bu yüzden rc6z'den itibaren orada Mac'i uyutmuyor: Elma menüsü > Uyku ekranları kapatır, Mac uyanık
kalır, bir tuş ya da fare görüntüyü geri getirir (rc6z'den önce: uyanınca kara ekran). 0.1.0'dan beri `sudo nvram navi48-s3foreign=1` orada da gerçek uykuya izin verir (DisplayPort ana monitör, HBR2 x 4).

**4. Bir uygulama açılır açılmaz kapanıyor ya da Mac'te Metal / OpenGL olmadığını söylüyorsa klasörü aranmamıştır.** Sürücü GPU'yu yalnızca
bulduğu uygulamalara verir: Uygulamalar, Masaüstü, İndirilenler, Steam oyunları, X-Plane'in kendi klasörü ve diğer disklerin en üst klasörü.
Başka bir klasörün içindeki uygulama reddedilir; OpenGL ya da Metal isteyen bir uygulama daha açılırken çökebilir (klasörü aranmadan önce X-Plane 12 böyleydi).
**Çözüm: uygulamayı süreç adıyla (Etkinlik Monitörü'nde göründüğü gibi) ekleyin, yaklaşık 30 saniye bekleyip yeniden açın.** Yeniden başlatma gerekmez, kayıt güncellemelerden sonra da kalır.

```bash
sudo /usr/local/navi48/python/bin/python3 -I -B /usr/local/navi48/apps/apps2.py --allow "X-Plane"
```
