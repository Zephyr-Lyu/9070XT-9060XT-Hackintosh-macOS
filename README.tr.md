<a id="top"></a>

<div align="center">

[English](README.md) · **Türkçe** · [中文](README.zh-CN.md)

<img src="docs/images/cover.jpg" width="100%" alt="AMD Radeon RDNA 4 · macOS Tahoe · OpenCore">

# <img src="docs/images/mark.svg" width="34" alt=""> macOS için RDNA4 sürücüsü

OpenCore ile macOS Tahoe 26 çalıştıran bilgisayarlarda AMD Radeon RX 9070, RX 9070 XT ve RX 9060 XT için açık kaynaklı grafik sürücüsü.

**[İndir](#downloads) &nbsp; · &nbsp; [Kurulum veya güncelleme](#install) &nbsp; · &nbsp; [Özellikler](#features) &nbsp; · &nbsp; [Test edilen kartlar](#boards) &nbsp; · &nbsp; [Belgeler](#docs)**

[![Son sürüm](https://img.shields.io/github/v/release/ekremx25/9070XT-9060XT-Hackintosh-macOS?style=flat-square&color=ED1C24&label=release)](https://github.com/ekremx25/9070XT-9060XT-Hackintosh-macOS/releases/latest)
[![İndirmeler](https://img.shields.io/github/downloads/ekremx25/9070XT-9060XT-Hackintosh-macOS/total?style=flat-square&color=007AFF)](https://github.com/ekremx25/9070XT-9060XT-Hackintosh-macOS/releases)
[![Stars](https://img.shields.io/github/stars/ekremx25/9070XT-9060XT-Hackintosh-macOS?style=flat-square&logo=github&color=8957E5)](https://github.com/ekremx25/9070XT-9060XT-Hackintosh-macOS/stargazers)
[![CI](https://img.shields.io/github/actions/workflow/status/ekremx25/9070XT-9060XT-Hackintosh-macOS/ci.yml?branch=main&style=flat-square&label=CI)](https://github.com/ekremx25/9070XT-9060XT-Hackintosh-macOS/actions/workflows/ci.yml)
[![Lisans](https://img.shields.io/badge/license-MIT%20%2B%20third--party-blue?style=flat-square)](THIRD-PARTY.md)

</div>

<a id="downloads"></a>

## 📦 Sürüm dosyaları

**v1.0.1** · Kart masaüstünde dinleniyor, daha güvenli uyanma, Shadow of the Tomb Raider, X-Plane 12 ve Apple Fotoğraflar.

| Dosya | Kullanım amacı |
|---|---|
| 📥 [RDNA4-macOS-1.0.1.dmg](https://github.com/ekremx25/9070XT-9060XT-Hackintosh-macOS/releases/download/v1.0.1/RDNA4-macOS-1.0.1.dmg) | **Sürücü** kurulumu veya güncellemesi |
| 🔐 [SHA256SUMS-1.0.1.txt](https://github.com/ekremx25/9070XT-9060XT-Hackintosh-macOS/releases/download/v1.0.1/SHA256SUMS-1.0.1.txt) | Açmadan önce sürücü DMG’sini doğrulama |
| 🎛️ [RDNA4-Control-1.18.5.dmg](https://github.com/ekremx25/9070XT-9060XT-Hackintosh-macOS/releases/download/v1.0.1/RDNA4-Control-1.18.5.dmg) | İsteğe bağlı · GPU izleme ve ayarlama |
| 🧩 [Adobe-AMD-Fix-1.2.dmg](https://github.com/ekremx25/9070XT-9060XT-Hackintosh-macOS/releases/download/v1.0.1/Adobe-AMD-Fix-1.2.dmg) | İsteğe bağlı · Ryzen sistemlerde Adobe uygulamaları |

[Sürüm notları](https://github.com/ekremx25/9070XT-9060XT-Hackintosh-macOS/releases/tag/v1.0.1)

<details>
<summary>Sürüm yenilikleri ve kartlara göre değişiklikler</summary>

- **1.0.1 ile gelenler** — Grafik çekirdeği masaüstünde dinleniyor: bir RX 9070 XT'de tüketim 108–122 W'tan 47–50 W'a indi (#37). Uykudan uyanırken ekran saatleri artık ekranlar yanmadan ayarlanıyor; ana 4K ekran bir kez siyah kalmıştı. Shadow of the Tomb Raider'daki siyah lekeler gitti, X-Plane 12 bulunuyor ve doğru aydınlanıyor, Apple Fotoğraflar kartla çiziyor, yoğun Mac'te açılış denetimi daha zor başarısız oluyor. İlk ikisi şimdiye kadar yalnızca RX 9070 XT kartlarda çalıştırıldı. [Tam liste](CHANGELOG.md#101)
- **RDNA4 Control'da Overclocking sayfası** — Kartın güç sınırını (yüzde ya da watt), en yüksek GPU hızını, en yüksek VRAM hızını (RX 9070 ailesi) ve daha düşük bir voltajı ayarlayın; hız, voltaj, watt ve sıcaklık aynı sayfada görünür. Sürücü kartın kendi sınırlarının dışında bir değer kabul etmez. Güç sınırı hemen, voltaj, hızlar ve VRAM yeniden başlatınca geçerli olur. Mac donarsa ya da zorla kapatılırsa kart bir sonraki açılışta fabrika değerleriyle başlar.
- **Uygulamayla değişen profiller** — En çok sekiz profil; her birinin kendi güç sınırı, en yüksek ve en düşük GPU hızı ve busy boost ayarı var. Profil, uygulaması açılınca devreye girer, kapanınca biter. Ana monitör DisplayPort'ta ve 60 Hz'in üzerindeyse bu, video oynarken de olur ve video durmaz; 60 Hz'de değişiklik videoyu bekleyebilir. RDNA4 Control açık olmalıdır. Fikir ve yerleşim Linux'taki [LACT](https://github.com/ilya-zlobintsev/LACT)'tan geliyor; kod bize ait.
- **Akıllı busy boost** — Off ve Always'in yanında üçüncü seçenek: oyunlar ve ağır programlar kartı en yüksek hızda tutar, tarayıcı ve video tutmaz. Güncelleme sizin ayarınızı değiştirmez; Overclocking sayfasında Smart'ı seçin. Artık yeniden başlatma gerekmiyor.
- **Metal hızı** — 6 Aralık sürümlerinden beri pencere çizimi, kartı iki iş arasında dinlenmeye geçiriyor ve Geekbench 7'de yaklaşık %5 kaybettiriyordu. Düzeltildi.
- **Tarayıcıda 3B sayfalar (26 Aralık düzeltmesi, Metal 312)** — Işıklı sahnesi ve tek gölge haritası olan WebGL oyunları siyah kalıyor ve bütün masaüstünü yavaşlatıyordu. Aynı sürüm numarasıyla düzeltildi: indirdiğiniz dosyada düzeltme varsa RDNA4 Install, Metal 312 gösterir.
- **RDNA4 Control 1.18.5** — Yeni pencere, seçtiğiniz değerleri gösteren menü çubuğu paneli, Zero RPM düğmesi ve İngilizcenin yanında Türkçe, Japonca ve Çince. Fan değişiklikleri yeniden başlatınca geçerli olur.
- **Bilinen sorunlar** — Yalnızca bir RX 9070 XT'de denendi (Rise of the Tomb Raider ve Euro Truck Simulator 2 ile de), RX 9060 XT'de denenmedi. Sürücü kartın sınırlarını bulamazsa hız aşırtma ayarları o kartta kapalı kalır. Fazla düşük voltaj ya da fazla yüksek hız Mac'i dondurabilir; testlerimizde -60 mV ve yükseltilmiş VRAM hızıyla bir kez dondu. Küçük adımlarla gidin. HDR açılırken ekran kısa süre kararabilir.
- **Kurulum** — Önyüklenebilir bir EFI yedeği bulundurun. Dosyaları `SHA256SUMS-1.0.1.txt` ile doğrulayın, `RDNA4-macOS-1.0.1.dmg` dosyasını açın, RDNA4 Install'ı çalıştırıp yeniden başlatın. macOS sorarsa yeniden başlatmadan önce Sistem Ayarları > Gizlilik ve Güvenlik bölümünden sistem uzantılarına izin verin. Yeni sayfalar için `RDNA4-Control-1.18.5.dmg` gerekir: uygulamayı Uygulamalar klasörüne sürükleyip eskisinin yerine koyun. İsteğe bağlı Adobe AMD Fix 1.2 değişmedi.

**0.10.10 ile gelen yeniliklerin tam listesi [değişiklik günlüğünde](CHANGELOG.md#01010).** 0.10.9 (çizim başına çok daha az iş yapan OpenGL, XFX kartlarda HDMI) ve 0.10.8 (akıcı pencereler, tek monitörde donanımla video, daha hızlı Vulkan oyunları) ile gelenler [değişiklik günlüğünde](CHANGELOG.md).

</details>

<p align="right"><a href="#top">↑ Başa dön</a></p>

<a id="gpu"></a>

## 🖥️ Genel bakış

| Kart | Durum |
|---|---|
| 🟢 **RX 9070 XT** (Navi 48) | Geliştiricinin sisteminde DisplayPort üzerinden 4K 160 Hz ve 1080p 165 Hz birlikte test edildi. |
| ⚪ **RX 9070** (Navi 48) | Aşağıdaki testler XT modeline ait. RX 9070 için ayrı bir sonuç listelenmiyor. |
| 🟠 **RX 9060 XT** (Navi 44) | **Deneysel** · Belirli kartlarda masaüstü, Metal, donanımla video ve DisplayPort + HDMI çalıştırıldı. Ekran yönlendirmesi ve yenileme hızı sınırları kart modeline bağlıdır |

Kartınız ve ekran düzeniniz için güncel sürüm notlarını ve bilinen sorunları okuyun. [Bilinen sorunlar](docs/KNOWN_ISSUES.md)

<p align="right"><a href="#top">↑ Başa dön</a></p>

<a id="requirements"></a>

## 📋 Gereksinimler

- AMD Radeon RX 9070, RX 9070 XT ya da RX 9060 XT takılı, OpenCore kullanan bir PC.
- macOS 26 Tahoe. Kayıtlı test sistemleri 26.7.2 ile 26.7.5 arasındaki sürümleri kullanır.
- Yaklaşık 2 GB boş disk alanı, yönetici hesabı ve USB bellekte çalışan EFI klasörünüzün yedeği.
- RDNA4 Install, kurulum ve güncelleme için OpenCore’da `Misc → Security → Vault` ayarının `Optional` olmasını gerektirir.

> [!WARNING]
> AMFI açık kalır. Kurucu ilk kurulumda `/Library/GPUBundles` klasörüne yazabilmeyi denetler. `csr-active-config` için tek bir değer aramaz. [Kurulum kılavuzundaki ayarlar](installer/README-INSTALL.md) kext imzası ve dosya sistemiyle ilgili SIP korumalarını azaltır. Sırf video oynatmak için SIP ayarlarını değiştirmeyin. [Güvenlik ayrıntıları](SECURITY.md)

macOS 27 portunun sürümleri ve kurulum talimatları ayrı depoda bulunur. [macOS 27 deposu](https://github.com/ekremx25/9070XT-Hackintosh-macOS27)

<p align="right"><a href="#top">↑ Başa dön</a></p>

<a id="install"></a>

## 🛠️ Kurulum veya güncelleme

![DMG’yi doğrula, EFI’yi yedekle, kur ve yeniden başlat](docs/images/install-tr.svg)

Kurucu OpenCore `config.plist` dosyanızı düzenler, yedek alır ve açılış menüsüne bir kurtarma girdisi ekler. Kurmadan önce çakışan RDNA4 sürücülerini veya GPU yamalarını devre dışı bırakın. [Kurulum kılavuzu](docs/INSTALL.md) · [Elle kurulum](installer/README-INSTALL.md#manual-install-for-experts)

1. Sürüm sayfasından DMG'yi ve sürüm numaralı sağlama toplamı dosyasını indirin. DMG'nin SHA-256 değerini bu dosyayla karşılaştırın.
2. DMG'deki `READ FIRST.txt` dosyasını okuyun ve EFI klasörünüzü USB belleğe yedekleyin.
3. **RDNA4 Install** uygulamasını açın. macOS engellerse kurulum kılavuzundaki adımları izleyin. Mevcut kurulum için **Update** seçin.
4. Değişiklikleri inceleyin, parolanızı macOS'un penceresine girin ve yeniden başlatın. macOS RDNA4FB için izin isterse **Sistem Ayarları -> Gizlilik ve Güvenlik** bölümünden izin verin.
5. İlk açılışta uygulamaları açmadan önce yaklaşık üç dakika bekleyin. [İlk açılış ayrıntıları](docs/INSTALL.md#good-to-know-before-you-start)

### Geri dönüş

macOS açılıyorsa **Applications -> RDNA4 -> RDNA4 Uninstall** sürücüyü kaldırır ve eski OpenCore yapılandırmasını geri getirir. Masaüstü gelmiyorsa OpenCore menüsünden **RDNA4: Remove the driver (restore the pre-install config)** girdisini seçin ya da EFI yedeğinizden açın. [Elle kaldırma](installer/README-INSTALL.md#manual-uninstall)

<p align="right"><a href="#top">↑ Başa dön</a></p>

<a id="features"></a>

## ⚡ Özellikler ve kayıtlı doğrulamalar

Bu sonuçlar belirli sürümlere ve donanım düzenlerine aittir; her sürümde neyin denendiği [değişiklik günlüğünde](CHANGELOG.md) yazar.

<p align="center"><img src="docs/images/metal.jpg" width="44%" alt="Metal"> <img src="docs/images/video.jpg" width="55%" alt="VCN"></p>

### ⚡ Metal · OpenGL · Vulkan

| Alan | Kayıtlı davranış |
|---|---|
| Masaüstü ve Metal | WindowServer ve uygulamalar Metal kullanır |
| OpenGL | Apple'ın GL-on-Metal katmanıyla çalışır; karede 4.000 çizim yapan test programımızda 0.10.9 ile yaklaşık 70 FPS'ten 128 FPS'e çıktı (RX 9070 XT) |
| Vulkan oyunları | **RDNA4 Vulkan Games** ile çevrilen oyunlar RDNA4'ün kendi Vulkan sürücüsünü kullanır; Euro Truck Simulator 2, 2560×1440'ta 110–120 FPS (0.10.8, RX 9070 XT), yukarıdaki sahnede 160 FPS (0.10.10) ile çalıştı |
| Web grafikleri | WebGL, Safari WebGPU hesaplaması ve PNG okuması; sürüme özel kontroller sürüm notlarında |

### 🎬 Donanım hızlandırmalı video

H.264/HEVC çözme ve kodlama, VP9 ve AV1 yolları; donanım kullanımı codec, çözünürlük, uygulama ve sürüm doğrulamasına bağlıdır

### 🌈 Ekranlar ve HDR

| Alan | Kayıtlı davranış |
|---|---|
| Ekranlar | Referans 4K DisplayPort monitörde 160 Hz, ikinci ekranda 165 Hz; EDID'ye göre modlar ve ekran düzenine bağlı HDMI modları |
| Çalışırken bağlantı | Video oynatımı sırasında da ikinci ekranı takma, çıkarma ve taşıma testleri; ana ekranı taşıma isteğe bağlıdır |
| Ölçekli HiDPI | Referans 4K monitörde ölçekli çizim modları |

### 🎛️ RDNA4 Control

| Alan | Kayıtlı davranış |
|---|---|
| Hız aşırtma ve profiller | Kartın kendi sınırları içinde güç sınırı, hızlar, VRAM ve daha düşük voltaj; uygulamayla değişen profiller (0.10.10, RX 9070 XT; RX 9060 XT'de denenmedi) |
| Fanlar | Kartın otomatik eğrisi, Quiet/Cool önayarları, sürekli fan ve özel beş noktalı eğri |
| Sensörler | Hızlandırıcı istatistikleri ve isteğe bağlı VirtualSMC; RX 9060 XT telemetrisinin ayrı ayarları vardır |

<img src="docs/images/rdna4-control-overclocking.png" alt="RDNA4 Control 1.18.5, Overclocking sayfası: anlık değerler, yüzde ve watt olarak güç sınırı, busy boost, hızlar ve voltaj" width="860">

*Overclocking sayfası. Değerler geliştiricinin kendi kartı içindir, öneri değildir.*


HDR, VRR, fan, video ve sensör ayarları kılavuzda açıklanır. [Ayarlar](docs/SETTINGS.md)

Açılış çözünürlüğü için bir şey yapmanız gerekmez: RDNA4 Install (0.10.6 ve sonrası) EFI `config.plist` içindeki OpenCore `UEFI -> Output -> Resolution` değeri boş veya 2560 pikselden darsa onu `Max` yapar. `Max` ile açılışta görüntü gelmezse monitörün desteklediği bir değer yazın (örneğin `3840x2160`, `2560x1440`); kurucu buna dokunmaz. macOS masaüstü çözünürlüğünü ve Hz değerini ayrıca Sistem Ayarları -> Ekranlar bölümünden ayarlayın.

RDNA4 Control -> Overclocking sayfasında normal kullanım için **Busy boost**'u **Smart** yapın ve **Minimum GPU Clock** değerini en altta (kapalı) bırakın. En düşük hız boşta güç tüketimini artırır.

### 🎮 Oyun ve performans testleri

*RX 9070 XT · Tek sahnede ölçülen anlık değerler*

| League of Legends | Rise of the Tomb Raider | Euro Truck Simulator 2 |
|:---:|:---:|:---:|
| [**196 FPS**](docs/images/lol-rx9070xt.jpg) | [**144 FPS**](docs/images/tomb-raider-rx9070xt.jpg) | [**160 FPS**](docs/images/ets2-rx9070xt.jpg) |

<details>
<summary>RX 9070 XT • Oyun görüntüleri ve Geekbench Metal sonuçları</summary>

![OpenGL · RX 9070 XT · ~70 → 128 FPS](docs/images/opengl.svg)

![macOS Tahoe 26.7.3 üzerinde RX 9070 XT ile League of Legends, 4K, 196 FPS](docs/images/lol-rx9070xt.jpg)
*RX 9070 XT ile League of Legends, macOS Tahoe 26.7.3, 4K: 196 FPS (rc7m, Metal 285). Bu sonuç belirtilen sürüm ve sisteme aittir.*

<table>
<tr>
<td width="50%"><img src="docs/images/tomb-raider-rx9070xt.jpg" alt="RX 9070 XT ile Rise of the Tomb Raider, 144 FPS"></td>
<td width="50%"><img src="docs/images/ets2-rx9070xt.jpg" alt="RX 9070 XT ile Euro Truck Simulator 2, 160 FPS"></td>
</tr>
<tr>
<td>RX 9070 XT ile Rise of the Tomb Raider: bu sahnede 144 FPS (0.10.10'un çekirdek sürücüsü)</td>
<td>RX 9070 XT ile Euro Truck Simulator 2, 2560×1440: bu sahnede 160 FPS (0.10.10'un çekirdek sürücüsü)</td>
</tr>
</table>

<img src="docs/images/geekbench7-rx9070xt.png" alt="Geekbench 7.1.2 Metal puanı 181335" width="420">

*RX 9070 XT ile Geekbench 7.1.2 Metal: 181.335; 0.10.10'un bir deneme sürümü, düşürülmüş voltaj ve 2650 MHz VRAM ile (fabrika ayarı değil).*

</details>

<p align="right"><a href="#top">↑ Başa dön</a></p>

<a id="boards"></a>

## 🔎 Çalıştırıldığı kartlar

| Kart | Model | Kayıtlı kullanım | Bildirilen sürüm |
|---|---|---|---|
| RX 9070 XT | PowerColor (PCI alt sistem 148c:2435) | Geliştiricinin günlük sistemi; DisplayPort'ta 4K 160 Hz + 1080p 165 Hz; 0.10.0'ın GPU kontrolleri ve 0.10.9'un OpenGL görüntü testi; 0.10.10 ile Rise of the Tomb Raider ve Euro Truck Simulator 2 | 0.1.9–0.10.10 |
| RX 9070 XT | Swift dahil XFX | Metal masaüstü, DisplayPort'ta 2560×1440 144 Hz ve 2560×1080 200 Hz kullanıcı bildirimleri. Yanındaki HDMI monitör 0.10.8'e kadar karanlık kalıyordu; 0.10.9'un açması bekleniyor, bu kartta henüz doğrulanmadı | rc6c–rc6v, 0.10.8, [#2](https://github.com/ekremx25/9070XT-9060XT-Hackintosh-macOS/issues/2) ve [#3](https://github.com/ekremx25/9070XT-9060XT-Hackintosh-macOS/issues/3) |
| RX 9060 XT | Sapphire PULSE (1da2:a493) | Masaüstü/Metal, DP + HDMI, yalnız HDMI ve donanımla video bildirimleri; Geekbench Metal sonuçları 89.469 ve 97.573; 16 GB kart ve 2560×1440 DP ekranla 0.1.9 sorunsuz bildirildi | rc4r–rc6x, 0.1.9 |
| RX 9060 XT | Sapphire Nitro+ 16 GB | DP açıkken HDMI karanlık ve 310 Hz monitörde 240 Hz sınırı bildirildi; HDMI ikinci ekran ve 120/240 Hz geçişleri tester tarafından doğrulandı; 310 Hz doğrulanmadı | 0.1.9, [#15](https://github.com/ekremx25/9070XT-9060XT-Hackintosh-macOS/issues/15) |
| RX 9070 XT | Sapphire PURE 16 GB | Tester, HDMI ikinci ekran bağlıyken DisplayPort üzerinde 2560×1440 165 Hz çalışmasını doğruladı (#27) | 0.10.2-hdmi7 |

<p align="right"><a href="#top">↑ Başa dön</a></p>

<a id="docs"></a>

## 📚 Belgeler

| [![Ekran ve HDR ayarları](docs/images/dual-display.png)](docs/SETTINGS.md) | [![Sürücü bileşenleri ve derleme rehberi](docs/images/gpu-layers.png)](docs/BUILDING.md) |
|:---:|:---:|
| **[Ekran ve HDR ayarları](docs/SETTINGS.md)** | **[Sürücü bileşenleri ve derleme rehberi](docs/BUILDING.md)** |

<em>Temsili görseller</em>

| Belge | Ne zaman okunmalı |
|---|---|
| [Kurulum ve ilk açılış](docs/INSTALL.md) | Kurmadan veya güncellemeden önce |
| [Ayarlar](docs/SETTINGS.md) | HDR, renk, döndürme, VRR, fanlar, Safari, AV1 ve anahtarlar |
| [Bilinen sorunlar](docs/KNOWN_ISSUES.md) | Hata veya ekran düzeni sınırını araştırırken |
| [Değişiklik günlüğü](CHANGELOG.md) | Sürümler ve önceki test sonuçları için |
| [Depo yapısı ve derleme](docs/BUILDING.md) | Kaynak kodu derlerken veya incelerken |
| [Paket doğrulama](docs/RELEASE.md) | Paket dosyalarını kaynakla karşılaştırırken |
| [Katkıda bulunma](CONTRIBUTING.md) | Sorun bildirirken veya değişiklik gönderirken |
| [Güvenlik](SECURITY.md) | Kurulumun güvenlik değişikliklerini öğrenirken |

<details>
<summary>Sürücü bileşenleri</summary>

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

### 🗺️ [Yol haritası](docs/ROADMAP.md) · [Marka kılavuzu](docs/BRAND.md)

<details>
<summary>Proje afişleri</summary>

![RDNA 4](docs/images/rdna4-macos.jpg)

![Metal, 4K HiDPI, video hızlandırma, HDR, çoklu ekran ve fan kontrolü. RX 9060 XT desteği deneyseldir.](docs/images/rdna4-features.jpg)

</details>

<p align="right"><a href="#top">↑ Başa dön</a></p>

<a id="issues"></a>

## 🐞 Sorun bildirme

Sürümü, kart modelini, macOS sürümünü, monitörleri ve bağlantıları yazarak bir issue açın ve **RDNA4 Report** uygulamasının ZIP dosyasını ekleyin. [Bildirim formu](https://github.com/ekremx25/9070XT-9060XT-Hackintosh-macOS/issues/new/choose) · [Katkıda bulunma](CONTRIBUTING.md)

<p align="right"><a href="#top">↑ Başa dön</a></p>

<a id="credits"></a>

## 🤝 Emeği geçenler

<a href="https://github.com/ekremx25"><img src="https://github.com/ekremx25.png?size=96" width="44" alt="ekremx25"></a> <a href="https://github.com/Zephyr-Lyu"><img src="https://github.com/Zephyr-Lyu.png?size=96" width="44" alt="Zephyr-Lyu"></a> <a href="https://github.com/moka12579"><img src="https://github.com/moka12579.png?size=96" width="44" alt="moka12579"></a> <a href="https://github.com/poorlymac"><img src="https://github.com/poorlymac.png?size=96" width="44" alt="poorlymac"></a>

[Tüm katkıda bulunanlar](https://github.com/ekremx25/9070XT-9060XT-Hackintosh-macOS/graphs/contributors)

Bu çalışma Navi48 / Cobalt64 temelleri, RDNA4FB (Sunneva N. Mariu), Mesa RADV, NullMoth Systems değişiklikleriyle metal2vulkan (Anees Iqbal), AMD'nin Linux amdgpu kodu ve firmware'i, Lilu, OpenCore, AMFIAnchor (acidanthera, b00t0x) ve rcodesign (Gregory Szorc) üzerine kurulmuştur.

Overclocking sayfası ve ayar profilleri fikir ve yerleşim olarak [LACT](https://github.com/ilya-zlobintsev/LACT)'ı (Ilya Zlobintsev, MIT) izler; menü çubuğu paneli [RyzenStatus](https://github.com/DrogaBox/ryzenstatus-utils)'tan (DrogaBox) esinlendi. İkisinin de kodu kullanılmadı.

AV1/VP9 ayrıştırıcısı, eklenti yapısı ve YouTube betiği DrogaBox ile Izzy'nin çalışmasından yararlanır. [vcn-video-decoders](https://github.com/wh0ami7/vcn-video-decoders) · [MIT bildirimi](LICENSES/vcn-video-decoders-MIT-LICENSE.txt)

#17–#23, #37 (kart masaüstünde dinleniyor) ve kurtarma bağımlılıkları için **Zephyr-Lyu**'ya, #16, #36 (OpenGL) ile ETS2 ve sensör katkıları için **moka12579**'a, #38–#42 (X-Plane 12, Apple Fotoğraflar ve yoğun Mac'te açılış) için **poorlymac**'e teşekkürler. Test ve yardımları için **Roigo** ve **moka6483**'e, donanım raporu gönderen herkese ayrıca teşekkür ederiz.

<p align="right"><a href="#top">↑ Başa dön</a></p>

<a id="license"></a>

## 📄 Lisans

Projenin kendi kodu MIT lisansını kullanır. Diğer projelerden gelen bileşenler LGPL-3.0-or-later, BSD-3-Clause, MIT ve AMD firmware koşulları dahil kendi lisanslarını korur. Bildirimleri ve lisans metinleri depoda bulunur. [Proje lisansı](LICENSE) · [Üçüncü taraf bileşenler](THIRD-PARTY.md) · [Lisans metinleri](LICENSES/)

<p align="right"><a href="#top">↑ Başa dön</a></p>

<a id="support"></a>

## ❤️ Projeyi destekleyin

Projelerimi boş zamanımda geliştiriyorum. Devam edebilmeleri için yardımınıza ihtiyacım var. Bu proje işinize yarıyorsa küçük bir bağış bile gerçekten fark yaratır. Desteğiniz için teşekkür ederim! 🙏

- **PayPal:** [$5](https://paypal.me/EdenEko/5USD) · [$10](https://paypal.me/EdenEko/10USD) · [$15](https://paypal.me/EdenEko/15USD) · [$20](https://paypal.me/EdenEko/20USD) · [istediğiniz tutar](https://paypal.me/EdenEko)
- **Bitcoin (BTC, SegWit):** `bc1q0kawe2uadjrdy5rskaytcqqj88zxksqj98rn4q`
- **Ethereum (ETH, ERC20):** `0xe0705bcb96bfa2e753a107723e35c068b439812f`
- **USDT (TRC20 / Tron):** `TNgv4mS487ehi96rg5TF5Lgij9fbtASXMM`
- **YouTube:** [LinuxLifeX](https://www.youtube.com/@LinuxLifeX)

Lütfen her adres için yalnızca yanında yazan ağı kullanın. Başka bir ağdan gönderilen para kaybolabilir.

<details>
<summary>⭐ Star History</summary>

[![Star History](https://api.star-history.com/svg?repos=ekremx25/9070XT-9060XT-Hackintosh-macOS&type=Date)](https://www.star-history.com/#ekremx25/9070XT-9060XT-Hackintosh-macOS&Date)

</details>

<p align="right"><a href="#top">↑ Başa dön</a></p>
