# RX 9070 XT — HDR çıkışı: analiz ve aşamalı plan (24 Kasım 2026)

Kural (kullanıcı, 24 Kas): **HDR, kart kimliğine değil monitörün EDID'ine bağlı olsun.** Monitörün CTA-861 uzantısında
"HDR Static Metadata" bloğu (ext tag 6) ve ST2084/PQ EOTF biti varsa sürücü HDR'ı sunar; yoksa sunmaz. Navi 48, Navi 44
ve ikinci monitör aynı kurala tabi.

## 1. Bugünkü durum (ölçülen, hiçbir şey değiştirilmedi)

- `hdr/tools/hdrq.c` (salt-okunur, SkyLight `SLSDisplaySupportsHDRMode`): **iki monitör de 0** (XG27UCS ve GB-2717FF).
- System Information: iki ekran da "24-Bit Color (ARGB8888)".
- GB-2717FF'nin EDID'i macOS'a TAM (256 bayt) ulaşıyor ve içinde HDR var: ext tag 5 (Colorimetry: BT2020 RGB/YCC),
  ext tag 6 (EOTF: SDR + HDR gamma + ST2084, max 400 cd/m², ort. 400). Buna rağmen HDR yok
  -> **eksik olan sürücü tarafının yetenek bildirimi**, sadece EDID değil.
- XG27UCS: RDNA4FB macOS'a yalnızca 128 baytlık temel bloğu veriyor (`edidmonitor.hpp`, 0.0.7: CEA bloğundaki SVD'ler
  yüzünden macOS monitörü "TV" sayıp HiDPI ölçek seçicisini kaldırıyordu). Bayt 126 = 2 uzantı blok var, içerikleri
  henüz okunamadı (ioreg'de yayınlanmıyor; DDC/I2C okuma denemesi sürücüde kIOReturnNotReady ile güvenli şekilde reddedildi).

## 2. macOS'un istediği (Apple'ın kendi sürücülerinden çıkarılan)

Kaynak: SystemKernelExtensions.kc + dyld shared cache dizgileri (AMDRadeonX6000Framebuffer, AppleIntelFramebuffer, CoreDisplay).
- CoreDisplay mod listesini kullanıcı alanında kuruyor (`IOFBBuildModeList`, `CheckTimingWithRange(IOFBConnect,
  IODisplayTimingRangeV2, IODetailedTimingInformationV2)`, `IOFBTimingRange`, `IOFBDetailedTimings`); EDID'in CTA
  "HDRStaticMetadataDataBlock" bloğunu kendisi ayrıştırıyor (ProDisplayLibrary CTA861). HDR modu = zamanlama
  `dynamicRange = kIODynamicRangeHDR10`, `colorimetry = BT2020`, `bitsPerColorComponent = 10` ve sürücünün
  `IODisplayTimingRangeV2.supportedDynamicRangeModes/supportedColorimetryModes` içinde HDR10/BT2020 bildirmesi.
- Apple AMD sürücüsü: "Colorimetry - RGB, sRGB, BT601, BT709, BT2020, BT2100, DCIP3", "Dynamic Range - SDR, HDR10, Dolby",
  `getColorimetryCapabilities`, `getDynamicRangeCapabilities`, `prepareHDRStaticMetaDataPacket`, `applyVscInfoPacket`,
  "Mode rejected because HDR modes cannot be supported via this port".
- `kIOFBHDRMetaDataAttribute = 'hdrm'` (IOFBHDRMetaDataV1: ana renkler, beyaz nokta, max/min ışık, MaxCLL/MaxFALL) —
  WindowServer bunu framebuffer'a verir, sürücü HDR infoframe/SDP'ye çevirir.
- Bağlantı öznitelikleri: `' bpc'` (kConnectionColorDepthsSupported), `'\0grd'`/`'\0dpd'` (controller depth),
  `'colr'`/`'cyuv'` (renk modları).

## 3. Bizim sürücülerde olan / olmayan

| Parça | Durum |
|---|---|
| RDNA4FB 0.0.26 (XG27UCS) | sadece IO32BitDirectPixels / 8 bpc; getTimingRange, getTimingInfoForDisplayMode, ' bpc', 'colr', 'hdrm' YOK; EDID taban blok |
| Navi48Framebuffer (Accel 0.0.17, 2. monitör + HDMI) | aynı: 8 bpc, HDR özniteliği yok; EDID tam |
| AGDC yanıtları (`apple/display_pipe_guard.h`) | 0x921'de pixelEncoding/bpc/colorimetry/dynamicRange = 0 |
| Kernel tarama yolu | `scanRegister`/`scanXRegister`/`geom_check`/DP-frame yalnız format 8 (ARGB8888); flip/scanout_full 8 VEYA 10 kabul eder; SURFACE_CONFIG'i sadece modeset profilleri yazar (=8) |
| Metal 224 | 'BGRA' dışındaki yüzey "ekran yüzeyi" sayılmıyor (`n48s_classify`); tarama yuvaları hep ARGB8888 |
| Accel perform yolu | `source_admitted` 'BGRA' 4 bayt şartı; değilse kPfFormat -> görüntü donar (WindowServer çalışmaya devam eder) |
| DCN renk hattı | hiçbir LUT/CSC hesaplanmıyor; modeset profilleri her şeyi bypass'a yazıyor (CM bypass, MCM shaper/3DLUT/1DLUT 0, OGAM 0) |
| DP akışı (XG27UCS) | zaten **10 bpc RGB** (DP_PIXEL_FORMAT depth 2, MSA MISC0 0x40); MSA MISC1 bit6 (VSC SDP colorimetry) temizleniyor |
| Genel paket (SDP) yazıcı | sadece DSC PPS (`dcn41_dp_stream.c` GSP11-14, VPG_GENERIC_PACKET_*); HDR SDP / VSC SDP için kalıp olarak kullanılabilir |
| DMUB | info packet komutu yok (gerekmiyor, VPG doğrudan yazılabilir) |
| Linux kaynak ağacı | diskte yok; DCN 4.01 yazmaç ofsetleri port içinde var (DP_SEC_CNTL 0x2265, CNTL2 0x228d, VPG1 0x218c-0x2191, MSA_MISC 0x2248, HUBP SURFACE_CONFIG 0x05e5/+0xdc, CNVC 0x0ccf, OGAM/MCM seg3) |

## 4. Linux amdgpu DC'nin HDR yolu (DCN 3+/4.01, referans)

- `amdgpu_dm.c fill_hdr_info_packet()`: DRM HDR_OUTPUT_METADATA -> `hdmi_drm_infoframe` (CTA-861.3 Tip 0x87, sürüm 1,
  26 bayt: EOTF=2 ST2084, SMD id 0, primaries, white point, max/min mastering lum, MaxCLL, MaxFALL). DP için SDP başlığı
  HB0=0x00 HB1=0x87 HB2=0x1D HB3=0x13<<2 (=0x4C), yükün önüne 2 bayt (sürüm 0x01, uzunluk 0x1A) eklenir.
- `mod_build_vsc_infopacket()`: colorspace BT2020_RGB seçildiyse VSC SDP rev5 (HB2=0x05, HB3=0x13), DB16 = RGB + BT.2020 (6),
  DB17 = bpc (10 bpc = 2), ve MSA MISC1 bit6 = 1. Varsayılan Linux masaüstü HDR'ında monitörü HDR'a geçiren HDR SDP'dir.
- `enc3_update_dp_info_packets()`: VSC -> GSP0, SPD -> GSP2, HDR SMD -> GSP3; her biri VPG generic slotuna yazılıp
  DP_SEC_CNTL'de GSPn_ENABLE + DP_SEC_STREAM_ENABLE açılır, GSP_IMMEDIATE_UPDATE ile çerçeve sonunda geçerli olur.
- Renk: compositor PQ kodlu BT.2020 pikseli verdiğinde DC regamma'yı bypass/lineer bırakır; FP16 lineer verilirse
  MPC OGAM'a PQ eğrisi yüklenir (`mod_color_calculate_regamma_params` TRANSFER_FUNCTION_PQ, `mpc3_program_ogam`).

## 5. Aşamalı plan (her kurulum kullanıcının açık "evet"i ile; her aşama = 1 yeniden başlatma)

Genel güvenlik: kill switch = NVRAM `rdna4-hdr=0` (RDNA4FB `rdna4-noi2c` gibi /options'dan okur; config.plist'e
dokunulmaz). Her değişen dosya manifest'e işlenir (yoksa GPU'suz açılış). Değişen kextler için Privacy & Security "Allow" +
Auxiliary KC. Her aşamanın `install-hdrN.sh` / `rollback-hdrN.sh` betiği ve `backup/preHDRN` yedeği olur. Test öncesi
nbguard "verified" beklenir.

### Aşama 1 — "HDR anahtarı görünüyor mu?" (sadece yetenek bildirimi, görüntü yolu değişmez)
Bileşen: RDNA4FB 0.0.27 (+ ikinci monitör için Accel 0.0.18, isteğe bağlı aynı aşamada).
- EDID: taban blok + **temizlenmiş CTA uzantısı** — yalnızca ext tag 5 (Colorimetry) ve ext tag 6 (HDR Static Metadata)
  kalır; SVD/DTD/VSDB çıkarılır (TV bayrağı tetiklenmesin, HiDPI kalsın); sağlama toplamları yeniden hesaplanır. HDR bloğu
  yoksa bugünkü gibi taban blok. Ham EDID `RDNA4,EDIDRaw` olarak yayınlanır (XG27UCS'nin uzantıları ilk kez görülür).
- `getTimingRange` (IODisplayTimingRangeV2: RGB444, 8|10 bpc, sRGB|NativeRGB|BT2020, SDR|HDR10) ve her mod için
  `getTimingInfoForDisplayMode` (IODetailedTimingInformationV2, `kIODetailedTimingValid`); `' bpc'`, controller depth,
  `'colr'` yanıtları — hepsi EDID'den türetilir.
- `'hdrm'` kabul edilir, sadece kaydedilir (`RDNA4,HDRMetaData` özelliği + log), donanıma dokunulmaz.
- Bilinmeyen her öznitelik sorgusu loglanır (CoreDisplay'in ne sorduğunu öğrenmek için).
Test: `hdr/tools/hdrq` -> SupportsHDRMode=1; System Settings > Displays'te "High Dynamic Range" anahtarı; 160 Hz, HiDPI,
iki ekran aynen. Anahtar bu aşamada AÇILMAZ (açılırsa görüntü soluk/yanlış olur, zarar vermez; kapatınca döner).
Geri alma: rollback-hdr1.sh (RDNA4FB 0.0.26 + manifest) veya `rdna4-hdr=0`.
Belirsizlik: CoreDisplay sürücü-kendi-mod-listesinde HDR varyantı kurmayabilir; o zaman loglara göre ek yanıtlar (AGDC 0x921
alanları, IOFBDetailedTimings) aynı aşamanın 2. denemesi olur.

### Aşama 2 — 10-bit tarama (hâlâ SDR)
Bileşenler: kernel 0.0.994 (scanRegister/scanX/geom_check/DP-frame/perform_flow format 10 = ARGB2101010 kabul; HUBP +
CNVC SURFACE_PIXEL_FORMAT'ı yüzeye göre 8/10 yaz), Metal 225 ('l10r' 30-bit yüzeyi ekran yüzeyi say, yuva formatı
ARGB2101010; kopya zaten bayt-bayt 4 B/piksel), RDNA4FB (getPixelFormats'a IO30BitDirectPixels, derinlik indeksi 1,
getPixelInformation 10 bpc maskeleri), Accel perform yolu (kernel içinde `source_admitted`).
Test: System Information "30-Bit Color (ARGB2101010)", renkler doğru (kanal sırası!), gradyan bantlaşması azalır,
160 Hz canlı, ikinci ekran etkilenmez, oyun/Geekbench gerilemesi yok.
Geri alma: rollback-hdr2.sh (0.0.993 + Metal 224 + RDNA4FB 0.0.27 + manifest).
Bu en riskli aşama (3 bileşen); gerekirse 2a (kernel+Metal, FB yine 32-bit derinlik bildirir = davranış aynı) ve
2b (FB 30-bit bildirir) diye ikiye bölünür.

### Aşama 3 — HDR sinyali (monitör HDR moduna geçer)
Bileşenler: RDNA4FB (HDR10 zamanlaması seçildiğinde + 'hdrm' geldiğinde isteği kernel'e kaydeder, mod isteği
protokolüyle aynı yol: N48_DP_WANT benzeri), kernel 0.0.995 (`dcn41_dp_stream.c` PPS kalıbıyla: HDR Static Metadata SDP
-> VPG generic slot + GSP enable + DP_SEC_STREAM_ENABLE, GSP_IMMEDIATE_UPDATE; DPCD 0x2210 bit3 destekliyorsa VSC SDP
BT.2020 + MSA MISC1 bit6; HDR kapanınca paketleri kapat, MISC1'i geri al; 60/120/144/160 geçişlerinde koru).
Test: HDR anahtarını aç -> monitör OSD'si "HDR" gösterir; YouTube HDR (Safari), QuickTime HDR klip, açık/kapalı arası
geçiş temiz, 160 Hz korunur; kapatınca SDR renkler bugünküyle aynı.
Geri alma: anahtarı kapat; olmazsa `rdna4-hdr=0` + yeniden başlat; rollback-hdr3.sh.

### Aşama 4 — yalnız gerekirse
- WindowServer HDR'da FP16 ('RGhA', 8 B/piksel) isterse: HUBP ARGB16161616F (format 24/25) + kopya yolunun 8 B'ye açılması.
- Kompozitör lineer veri verirse: MPC OGAM'a PQ eğrisi (Linux color_gamma.c mantığı), gamut remap BT.709->2020.
- İkinci monitör (DP2 şu an 8 bpc) ve HDMI için aynı SDP/infoframe; Navi 44'te aynı kod (EDID kuralı).

## 6. Araçlar
- `hdr/tools/hdrq.c` — SkyLight'a her ekran için HDR desteği / açık mı sorar (salt-okunur). Derleme:
  `clang -O1 -o hdrq hdrq.c -framework CoreGraphics`
- `hdr/tools/edidread.c` — AMDRDNA4FB'nin IOI2C arayüzünden EDID okuma denemesi (0.0.26 kIOReturnNotReady verdi).

## 7. Aşama 1 — HAZIR (24 Kas 2026 ~03:10), KURULMADI

CoreDisplay 26.7.3 kodundan okunan kesin şartlar (`CoreDisplay::Display::SupportsHDRMode`, `FindIOModeIDForIODynamicRange`):
1. EDID ayrıştırması (LookExtensions) HDR static metadata bloğunu ve ST 2084 bitini bulmalı (IOFBConnect +0x200 / +0x1e4 bit 2).
2. Framebuffer'ın `IOFBTimingRange` (IODisplayTimingRangeV2) özelliğinde `supportedDynamicRangeModes` (ofset 0xea) HDR10 içermeli.
3. Mevcut modun `getTimingInfoForDisplayMode` detaylı zamanlaması olmalı ve aynı zamanlamalı, `dynamicRange = HDR10` olan BAŞKA bir mod
   bulunmalı. Apple ekranları (vendor 0x610) hariç tutuluyor.

RDNA4FB 0.0.27 (`hdr/fb027/rdna4fb`, yama `hdr/stage1/rdna4fb-0.0.26-to-0.0.27.patch`, kext `hdr/stage1/RDNA4FB.kext`,
ikili sha256 72e446eb…, UUID 4E4EE53A-29C1-31D7-B32B-A5DCC07F8E71):
- NVRAM/boot-arg `rdna4-hdr` bit maskesi; yok/0 = 0.0.26 ile aynı davranış. 1 EDID görünümü, 2 IOFBTimingRange, 4 mod başına
  detaylı zamanlama (kernel stream hedeflerinden: 60=533250 kHz 4000x2222, 120=1097750 4000x2287, 144=1277400 4000x2220,
  160=1404370 3936x2230), 8 HDR10 ikiz modlar (id | 0x100), 16 bağlantı öznitelikleri. 31 = hepsi.
- HDR yalnızca EDID'de PQ'lu HDR bloğu varsa sunulur (kart kimliğine bakılmaz). Karar mod listesiyle birlikte bir kez verilir.
- İkiz mod seçilince yalnızca kaydedilir (`RDNA4,HDRWanted`), çekirdeğe giden mod kaydı SDR id olarak kalır; bağlantıya dokunulmaz.
- OS'nin EDID'den ürettiği zamanlamalar (validateDetailedTiming / setDetailedTimings) reddedilir: mod listesi sürücünün kalır.
- Teşhis: `RDNA4,HDR` (karar + monitör HDR bilgisi), `RDNA4,EDIDRaw` (tam önbellek, XG27UCS'nin 3 bloğu), `RDNA4,HDRQueries`
  (macOS'un sorduğu cevapsız seçiciler), `RDNA4,HDRMetaDataCall` ('hdrm' değeri), `RDNA4,HDRSwitch`.
- Yeni içe aktarılan çekirdek sembolü yok (3 azaldı). Host testi: `tests/hdrcaps_test.cpp` (GB-2717FF'nin gerçek EDID'i) geçti.

Kurulum: `sudo sh hdr/stage1/install-hdr1.sh 31` (admin penceresiyle) -> Privacy & Security'de Allow -> yeniden başlat.
Geri alma: hızlı = `nvram -d rdna4-hdr` + yeniden başlat; tam = `hdr/stage1/rollback-hdr1.sh` (0.0.26 + liste, yedek backup/preHDR1).

Test (guard "verified" sonrası):
1. `ioreg -lw0 -c AMDRDNA4FB | grep RDNA4,HDR` -> "offered" mı; XG27UCS'nin HDR bloğu (EOTF, nit) ilk kez görünür.
2. `hdr/tools/hdrq` -> XG27UCS için SLSDisplaySupportsHDRMode=1 mi.
3. System Settings > Displays: "High Dynamic Range" anahtarı var mı. AÇMA (açılırsa görüntü soluk olur, kapatınca düzelir).
4. 160 Hz, HiDPI ölçek, iki ekran. Not: EDID değiştiği için macOS monitörü yeni sanıp çözünürlük/Hz/dizilimi varsayılana
   döndürebilir — yeniden seçilir.
5. Olmazsa `RDNA4,HDRQueries` + log (`log show --last boot --predicate 'eventMessage CONTAINS "RDNA4FB: hdr"'`) bir sonraki adımı söyler.

## 8. Aşama 2 incelemesi (24 Kas ~03:40) — plan sırası değişebilir

- Masaüstü yolu: CoreDisplay 3 IOSurface'e çizer -> Metal paketi (n48s_classify yalnız 'BGRA') GPU kopyasıyla 3 tarama yuvasına
  -> çekirdek HUBP adres çevirmesi. Ana monitörün yuvaları RADV dışa aktarımlarıyla ARGB8888 olarak kaydedilir; çekirdek
  scanRegister/scanPresent/geom_check canlı biçim 8 değilse reddeder; 160 Hz'de dp-pair (iki HUBP) yolu; mod geçiş profilleri
  SURFACE_CONFIG=8 yazar; konsol geri yüklemesi biçimi bilmez. 10-bit = çekirdek + Metal + (RADV ya da doğrudan çağrı) + FB + mod
  profilleri: büyük ve riskli iş.
- CoreDisplay biçim seçimi: GetNextSurface(istenen biçim) -> GetActualSurfaceFormat: istenen 'l10r' ise l10r, değilse BGRA; EDR
  başlık payı yüksekse 'RGhA'. Arama listeleri: RGhA -> [RGhA, l10r, BGRA], l10r -> [l10r, BGRA]. Desteklenen biçimler
  IOPresentment yeteneklerinden (IOPPixelFormatMask: BGRA 0x1000100000000, l10r 0x2000200000000, RGhA 0x4000400000000);
  çekirdeğimiz satır içi tampon kaydında PixelFormats = 1 (yalnız BGRA) bildiriyor.
- Sonuç: HDR büyük olasılıkla 8-bit BGRA yüzeyle de çalışır (CoreDisplay PQ kodlamasını kendi GPU geçişinde, 16384x1 LUT ile yapar).
  Öneri: önce HDR sinyali (eski Aşama 3: SDP), sonra 10-bit kalite iyileştirmesi. Kurulumsuz deney: HDR anahtarını ~15 sn aç/kapat,
  sürücü kaydı (RDNA4,HDRWanted, 'hdrm') + masaüstünün güncellenmeye devam edip etmediği + görüntü soluklaşması gözlenir.

## 9. Deney sonucu (24 Kas 03:15, kurulumsuz)
HDR açılınca macOS ikiz modu (0x122) seçti, CoreDisplay yeni ekran yüzeylerini 8-bit BGRA olarak yarattı (Metal sınıflandırması
kabul etti), masaüstü donmadan aktı; görüntü soldu (beklenen: PQ kodlu pikseller SDR olarak gidiyor). 'hdrm' hiç çağrılmadı ->
SDP'deki statik metadata EDID'den (temel bloğun renk koordinatları + HDR bloğunun ışık değerleri) kurulacak.
Yeni sıra: Aşama 2 = HDR sinyali (çekirdek: HDR Static Metadata SDP + gerekirse VSC SDP/MSA), Aşama 3 = 10-bit kalite.

## 10. Yeni Aşama 2 — HDR SİNYALİ: HAZIR (24 Kas ~04:00), KURULMADI
- Çekirdek 0.0.994 (`hdr/k994`, yama `stage2/kernel-993-to-994.patch`): `dcn41/dcn41_dp_hdr.c` (VPG1 genel paket yuvası 3'e CTA-861.3
  HDR Static Metadata SDP: başlık 00 87 1D 4C, yük 01 1A + 26 bayt; GSP3_ENABLE + DP_SEC_STREAM_ENABLE; kapatırken ana bit yalnız başka
  kullanıcı yoksa — 160 Hz'de DSC PPS GSP11 açık kalır), `src/dcn/navi48_dp_hdr.inc` (G/Ç, kilit, dpHdrSuspend), DP-want döngüsünde
  `dpHdrTick` (link sabitse aç/kapat; ilk açılış geçişi, her tur, dönüş ve her dp160TrialRate işlemi öncesi kapatır, 5 sn bekletir).
  Durum: `Navi48,HDR` özelliği + log "HDR: ...". İçe aktarılan semboller 0.0.993 ile aynı; değiştirilmemiş kopya kurulu 0.0.993 ile
  aynı kodu üretti. Testler: `hdr/tests/dp_hdr_test.c`, `hdr/tests/dphdr_abi_test.cpp` (XG27UCS'nin gerçek EDID'i).
- RDNA4FB 0.0.28 (`hdr/fb028`, yama `stage2/rdna4fb-0.0.27-to-0.0.28.patch`): özel çağrı `Navi48MainHdrV1` (Navi48DpHdr.h): macOS HDR10
  ikiz modunu seçtiyse + anahtar biti 32 açıksa wanted=1 ve EDID'den kurulmuş paket. Paket `RDNA4,HDRPacket` olarak yayınlanır.
  XG27UCS paketi: G(0.253,0.693) B(0.143,0.057) R(0.674,0.322) W(0.3125,0.3281), max 486, min 0.0968, MaxCLL 486, MaxFALL 486.
- Kurulum: `hdr/stage2/install-hdr2.sh 63` (çekirdek WD EFI + RDNA4FB /L/E + liste + NVRAM), Allow, yeniden başlat.
  Geri alma: hızlı `nvram rdna4-hdr=31` (sinyal yok) + yeniden başlat; tam `stage2/rollback-hdr2.sh`.
- Test: guard verified; `Navi48,HDR` = "RDNA4FB answers: SDR"; HDR anahtarını aç -> ~1 sn içinde "ON: HDR static metadata SDP ..."
  ve monitör OSD'sinde HDR; YouTube HDR / QuickTime; kapat -> "off (macOS turned HDR off)"; 60<->160 Hz geçişleri HDR açıkken
  (önce off, geçiş, 5 sn sonra ON). VSC SDP (BT.2020 renk bildirimi) yok: renkler yanlışsa sonraki adım.

## 11. Aşama 2 doğrulandı + 2b (VSC) HAZIR (24 Kas ~03:45)
- 03:30: HDR açılınca 1 sn içinde "ON: HDR static metadata SDP ... at link live 160", kullanıcı: monitör OSD'sinde HDR var. Ama
  "renkler biraz soluk" -> BT.2020 verisi renk bildirimi olmadan gidiyor (monitör BT.709 sanıyor olabilir).
- 2b: çekirdek 0.0.995 (`hdr/k995`, yama `stage2b/kernel-994-to-995.patch`): HDR açıkken VSC SDP rev 5 (00 07 05 13; DB16 0x06 =
  RGB + BT.2020, DB17 0x02 = 10 bpc full range) VPG1 yuva 0'a, GSP0 + MSA MISC1 bit 6; kapatırken üçü geri. RDNA4FB 0.0.29 (`hdr/fb029`):
  DPCD 0x2210 okunur (`DPCD,Snapshot` -> `DprxFeatures`), bit 3 varsa ve anahtar biti 64 açıksa flags=VSC. rdna4-hdr=127 = hepsi.
- Kurulum `stage2b/install-hdr2b.sh 127`; geri alma hızlı `nvram rdna4-hdr=63` (VSC'siz), tam `stage2b/rollback-hdr2b.sh`.

## 12. Aşama 3 (10-bit masaüstü) HAZIR (24 Kas ~04:10), KURULMADI
- macOS tarafı (IOPresentment 26.7.3 kodundan): ekran hattının biçimleri 0x711 "scaler" yanıtındaki alt girdi biçim alanından okunur
  (AGDCPixelFormatTypeToIOPresentment: bit0/16 = BGRA, bit1/17 = l10r, bit24 = RGhA). Çekirdek hep 0x00050005 (yalnız BGRA) diyordu;
  0x00070007 = BGRA + l10r. CoreDisplay HDR'da RGhA -> l10r -> BGRA sırasıyla dener (RGhA hiç bildirilmez).
- Çekirdek 0.0.996 (`hdr/k996`, `stage3/kernel-995-to-996.patch`): geom_check + 160 Hz çift-boru kontrolü 8 veya 10 kabul eder;
  scan_fmt_sync_locked (HUBPn SURFACE_CONFIG + DPPn CNVC_SURFACE_PIXEL_FORMAT, boru 0 ve çiftte 3) her çevirmeden önce; 60 Hz
  scanPresent flags bit0, 160 Hz DP frame isteği reserved0 bit0 = 10-bit; dp160TrialRate işlemlerinde gScanFmtBusy + biçim 8'e;
  konsol geri yüklemesi ve 60 Hz dönüşü 8'e; 0x711 DP uç noktası için RDNA4FB'nin Flag10Bit'i varsa 0x00070007.
- Metal 225 (`metal-build/in225`, `stage3/metal-224-to-225.patch`): 'l10r' ekran yüzeyi sayılır (kill file /private/tmp/n48m-no10bit);
  yuva başına biçim (A2R10G10B10 -> 10); 60 Hz'de 10-bit yuva doğrudan N48N_SEL_SCAN_PRESENT flags=1; 160 Hz'de reserved0=1.
- RDNA4FB 0.0.30: anahtar biti 128 -> Flag10Bit (HDR sunulan monitörde). rdna4-hdr=255 = hepsi.
- Kurulum `stage3/install-hdr3.sh` (çekirdek+FB, sonra Metal, EN SON NVRAM 255); geri alma hızlı `nvram rdna4-hdr=127`, tam
  `stage3/rollback-hdr3.sh`. Testler: `hdr/tests/stage3_pure_test.cpp`, `caps_test.cpp`, önceki üç test.
- 04:30 bağımsız inceleme (2 tur) sonrası düzeltmeler: 10-bit çevirme ASLA reddedilmez (red, kopya sonrası üretici yolunu "arıza" sayıyordu ->
  donma); bunun yerine sayaçlı biçim tutma (gScanFmtHold): dp160TrialRate işlemleri hızlı retlerden SONRA tutar, o süre çevirmeler kabul
  edilir ama biçim 8'dir; tutma bitince son ekrandaki karenin biçimine döner (gScanFmtLast yalnız başarılı çevirmede, konsol geri
  yüklemede 8). Geçiş motorunun salt-okunur ön kontrolü (dcn41_dp_modeset.c precheck/precheck_all) biçim satırlarında 10'u kabul eder
  (açılıştaki 160 Hz planı 10-bit masaüstünde beklemesin); test `hdr/tests/precheck_test.c` (eski kodda 10 reddediliyordu: kontrol).
  Metal yuva biçimini IOSurface kodundan ('l10r') alır.

## 13. Stage 3b (24 Nov, after the failed stage-3 boot): why 10-bit took the display down, and the fix

**What happened (04:09 boot, kernel 0.0.996 + Metal 225 + rdna4-hdr=255).** `/var/log/navi48-desktop-startup.log`:
`Kernel boot rates: failed: op 6 rc 3 result 3 phase 7 first 7 after 239 ms`. The cause is not in the kernel at all:

- Metal 225 told the kernel "this slot is ARGB2101010" inside the present itself: at 60 Hz by calling selector 12 through the Vulkan
  library's generic export (`radv_darwin_n48n_call`), at 120/144/160 Hz by `reserved0 = 1` in the DP frame request (selector 28).
- The library's gate (`acd_kext_call`) lets only selectors 22..26 through unchanged, 27/28 and 48/49 with fixed shapes. Selector 12
  -> **-1**, a DP frame request with `reserved0 != 0` -> **-EINVAL**, both WITHOUT a kernel call.
- Metal treats a failed present as fatal: `FAIL CLOSED / OFF (scanout-error)` + scanout release. No producer -> the boot's 60 -> 160
  transition fails in its preflight -> no desktop on the DP monitor.
- So the kernel's 10-bit path (0.0.996) has NEVER run on hardware yet.

Proof on the installed binary: `hdr/tests/s3b/libgate_test` (loads the library, calls the gate with a recording function in place of
IOConnectCallMethod): selector 12 -> rc -1, not reached; selector 28 reserved0=1 -> rc -22, not reached; selector 28 reserved0=0 ->
reached; selector 24 {0, slot, 0x101} -> reached, arguments unchanged.

My two earlier explanations (the 0x711 caps; "WindowServer never submits with Metal 225") were wrong: the n48-log files are early
snapshots and Metal's lines are rate-limited. The 04:24 boot (Metal 225 + rdna4-hdr=127) was healthy.

**The fix: kernel 0.0.997 + Metal 226** (RDNA4FB stays 0.0.30).

- Metal 226: the present calls are Metal 224's again, byte for byte the same calls. The format is a NOTE of its own before the present:
  selector 24 (SCANX_PRESENT) with instance 0, `in = {0, slot id, 0x100 | 1}` (`n48s_fmt_note`). A 10-bit slot is noted before every
  present; an 8-bit slot only when the kernel was last told 10. A failed note is never a failed present (8 failures in a row: stop asking).
- Kernel 0.0.997: `gScanSlotFmt[3]` (scan lock), `scanSlotFormat()`, `n1c_scan_slot_format()` (same admission as a present), client
  dispatch `case N48N_SEL_SCANX_PRESENT: if (si[0] == 0)`. `scanPresent` / `scanDpPrivatePresent` take the slot's noted format.
  **A present is never refused for the format any more** (`scan_fmt_apply_locked`): a plane that does not take 10 latches the path off
  for the boot (`gScanFmtDead`) and returns to 8 - wrong colours at worst, never no picture. The notes are reset by every console restore.
  The copy-source check of the transition (`surface()`) and the abort observation accept format 10 too (raw 32 bpp copies).
  New registry line `Navi48,ScanFmt` (from the DP-want tick): last present 8/10 bpc, the three slots, switches, notes, latched-off.
- Tests: `hdr/tests/s3b/` libgate_test (PASS), fmt_logic_test (the source text of the three decision functions: PASS), allow_fmt_test
  (the four format registers are in the write allowlist: PASS).
- Install: `hdr/stage3b/install-hdr3b.sh [255]` = kernel on the WD EFI + manifest line, Metal 226 (signed), NVRAM last. With bit 128 the
  switch is a **one-boot trial**: `/Library/LaunchDaemons/com.navi48.hdr10trial.plist` writes rdna4-hdr=127 back once RDNA4FB has read
  255 and deletes itself, so any restart returns to HDR-without-10-bit by itself. `keep-10bit.sh` after a good trial;
  `rollback-hdr3b.sh` undoes everything (kernel 0.0.996, Metal 224, 127). Backups: backup/preHDR3b, backup/preHDR3bmetal.
- After the boot, read: `ioreg -l -w0 | grep -o '"Navi48,ScanFmt" = "[^"]*"'`, `/var/log/navi48-desktop-startup.log` (PASS line),
  `/var/log/navi48-hdr10trial.log`, System Information > Graphics/Displays ("30-Bit Colour").
- Independent review of 0.0.997 / Metal 226 (05:00): nothing serious. Hardening taken from it: the latch-off needs 8 Presents in a row
  whose read-back is not 10 (a read-back that lags one VUPDATE is not a verdict); every "back to 8" outside a Present is WRITTEN, not
  compared, once a 10-bit Present was asked for in the boot (before that: 0.0.996's compare-only behaviour, so an 8-bit boot is unchanged);
  no resume to 10 on a faulted hold; notes cleared at acquire and slot unregister; a Present that was not flipped puts the format of the
  buffer on screen back; hdrDeepAdvertise is false after the latch-off; Metal: note state reset at acquire, scale refusal per format.
  Final binaries: kernel sha256 477019ed…cdebb (UUID A5860497-37AC-3B66-B42E-E8AF47832C89), Metal 226 in metal-build/in226.
  NOT installed: waits for the user's yes. The Metal install was not dry-run in a scratch root (the script is the one that installed 225).
- 05:08 trial boot (0.0.997 / Metal 226 / 255): verified by the guard after 51 s, live160. Kernel log of the boot: the login window's
  surfaces were 'l10r' -> plane ARGB2101010 at the first present (read-back right at once), the boot's 60 -> 160 transition ran under the
  format hold (8, then both pipes 10), the SDR desktop then went back to BGRA (plane 8). The 10-bit path works on the hardware.
- 05:15 10-bit verified with HDR on: CoreDisplay::GetActualSurfaceFormat gives BGRA until EDR headroom is requested (HDR content on
  screen), then RGhA -> 'l10r'. `hdr/tools/edrtest 12` (a CALayer with float pixels up to 4x SDR white) -> `Navi48,ScanFmt` = "last present
  10 bpc; slots 10/10/10" at live 160, no refusal in the logs. System Information still says "24-Bit Color" (the mode's depth).
  Open: keep-10bit.sh (permanent 255) after the user's yes; push to the repo after a yes.

## 14. HDR brightness pumping (24 Nov 05:10-05:40): cause and Metal 227
- Symptom: with HDR on, brightness / colours of the 4K monitor come and go; gone with HDR off; gone after a logout/login; back after a restart
  + HDR toggle. Same with rdna4-hdr 255 and 127, so not the 10-bit advertisement. Plane format, SDP packets, rate operations: all steady.
- Cause (cblog, `touch /private/tmp/n48m-cblog`, S lines): in HDR mode CoreDisplay composites into a working display surface, then its final
  GPUPass writes the PQ picture into the scanout surfaces. Metal presents a composite when the kernel's M6 table or the scanout flag knows
  the surface - by IOSurface id. The ids are reused when the surfaces are re-created at the HDR switch, so the working surface was presented
  (un-encoded picture between the encoded ones). After a logout the working surfaces had fresh ids and were skipped: no pumping.
- Metal 227: in HDR mode (RDNA4FB "RDNA4,HDRWanted" = on, polled every 300 ms) a main-monitor composite presents only into a surface a final
  pass has targeted since HDR came on; flags cleared at HDR on and when an id is identified again; the 8-entry table drops its oldest id
  instead of refusing. 'l10r' display surfaces only with switch bit 128 (else exactly Metal 224's classification). SDR unchanged.
  Install `hdr/stage3c/install-metal227.sh` (Metal only, restart), undo `rollback-metal227.sh`. NOT installed yet.
- Still open after it: 10-bit (255) needs a retest with 227; the same id-reuse weakness exists in SDR and for the HDMI instances (harmless
  there: the pre-final picture looks the same).
- 05:44 Metal 227 installed and verified: HDR switched on inside the session, log line "HDR mode ON: composite frames now present only...",
  cblog: working-surface composites "noslot", finals + their overlay composites presented; user: fixed. State: kernel 0.0.997, RDNA4FB 0.0.30,
  Metal 227, rdna4-hdr=127. Open: retest 255 (10-bit) with 227; push.

## 15. HDR without a boot-arg (RDNA4FB 0.0.31, built 24 Nov 05:50, NOT installed)
- An absent rdna4-hdr (no boot-arg, no NVRAM variable) = 127 on the card the other built-in defaults apply to; 0 still turns HDR off, 255
  adds the 10-bit desktop. Registry: "RDNA4,HDRSwitch" + new "RDNA4,HDRSwitchSource" (built-in default / boot-arg / NVRAM / absent (off)).
- `hdr/stage3d/install-fb31.sh`: kext into /L/E + manifest lines, then `nvram -d rdna4-hdr`; Allow + restart. Undo `rollback-fb31.sh`.
- 05:50 RDNA4FB 0.0.31 installed (Allow + restart) and verified: HDRSwitch 127, HDRSwitchSource "built-in default", no NVRAM variable, no
  boot-arg; guard verified, live160, HDR packets on. Final state: kernel 0.0.997, RDNA4FB 0.0.31, Metal 227.
