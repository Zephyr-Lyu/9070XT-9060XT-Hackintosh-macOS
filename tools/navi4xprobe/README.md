# Navi4xProbe 0.1.0 — read-only RDNA4 card identification

(Türkçe özet aşağıda.)

This kext does **not** drive your graphics card. It reads what the card is, so that the RX 9070 XT (Navi 48)
macOS driver can be ported to other RDNA4 cards, starting with the **RX 9060 XT (Navi 44)**:

- PCI identity (device, revision, board vendor / model), BAR sizes, PCIe link
- VRAM size
- the card's **IP discovery table**: every hardware block with its version and register bases, the
  shader engine / CU layout and which units are fused off
- whether the card's security processor (PSP) finished booting

It loads no firmware, sends no message to the card's processors, changes no clock, power or display setting,
and creates no device for applications. The only registers it writes are the indirect memory-window pair
(`MM_INDEX` / `MM_INDEX_HI`) it uses to read the discovery table, and it restores both afterwards.
It skips that read if another RDNA4 bring-up driver (`Navi48Bringup`) is attached.

It has been built and its report tool tested on an RX 9070 XT. **It has not yet run on a Navi 44 card.
You are the first.** Keep a way back (step 1).

## What you need

- A PC that boots macOS with **OpenCore** (any recent version), macOS 11 or later (tested target: macOS 26).
- The RDNA4 card installed. It does not matter whether macOS shows a picture on it today
  (an iGPU, another card or the firmware console are all fine).
- About 10 minutes, and one restart.

## Install (one boot)

1. **Keep a way back.** Copy your working `EFI` folder to a USB stick (or keep a second OpenCore
   config / boot entry). If the machine does not reach the desktop, boot from that USB stick and set the
   probe's `Enabled` to `False` (or remove `n4xprobe=1` from boot-args).
2. Mount your EFI partition and copy `Navi4xProbe.kext` to `EFI/OC/Kexts/`.
3. In `EFI/OC/config.plist`, add this entry to `Kernel → Add` (at the end of the list; the snippet is
   also in `config-snippet.plist`):

   | Key | Value |
   |---|---|
   | Arch | `x86_64` |
   | BundlePath | `Navi4xProbe.kext` |
   | Comment | `RDNA4 read-only probe` |
   | Enabled | `True` |
   | ExecutablePath | `Contents/MacOS/Navi4xProbe` |
   | MaxKernel / MinKernel | *(empty)* |
   | PlistPath | `Contents/Info.plist` |

4. In `NVRAM → Add → 7C436110-AB2A-4BBB-A880-FE41995C9F82 → boot-args`, add ` n4xprobe=1`
   (a space, then `n4xprobe=1`, after what is already there). Without this boot-arg the kext stays idle.
5. **If you use another RDNA4 driver** (for example a Cobalt64 / Navi 44 port with `Navi48Bringup.kext`,
   or RX4Darwin's `AMDRadeonRDNA4.kext`): for the best result disable it for this one boot
   (`Enabled = False`). The probe still runs with `Navi48Bringup` loaded, but then it does not read the
   discovery table.
6. Save, restart, boot macOS normally.

## Collect and send

Open Terminal in the folder of this kit and run (no password needed):

```
./n4x_collect.sh
```

It prints a short report and saves `n4x-report-<date>.tar.gz`. **Send that file back.** It holds only
the probe's own registry entry, its kernel log lines, the macOS version and the names of loaded
third-party kexts: no serial numbers, no user names, no other logs. You can open it and check.

If it says "Navi4xProbe is not running on this boot", check steps 2 to 4 (`kextstat` is not needed:
the script checks for you).

## Remove

Set the entry's `Enabled` to `False` (or delete it), remove `n4xprobe=1` from boot-args, delete
`EFI/OC/Kexts/Navi4xProbe.kext`. Nothing else was changed on your system.

## Files

| File | What |
|---|---|
| `Navi4xProbe.kext` | the kext (ad-hoc signed; OpenCore injects it, no approval prompt) |
| `n4x_collect.sh` | collects the report |
| `n4x_report.py` | turns the report into text (also: `n4x_report.py --binary <vbios dump>`) |
| `config-snippet.plist` | the `Kernel → Add` entry |
| `src/`, `Makefile`, `Info.plist` | the full source (`make MKSDK=/path/to/MacKernelSDK`) |

---

## Türkçe özet

Bu kext ekran kartını **sürmez**, sadece kartın ne olduğunu okur: PCI kimliği, bellek boyutu, kartın IP
discovery tablosu (her donanım bloğunun sürümü, shader/CU düzeni) ve PSP'nin açılıp açılmadığı. Firmware
yüklemez, saat, güç ya da ekran ayarına dokunmaz. Yazdığı tek şey, tabloyu okumak için kullandığı dolaylı
bellek penceresi (`MM_INDEX`); onu da eski hâline döndürür.

1. Çalışan `EFI` klasörünü USB'ye yedekle.
2. `Navi4xProbe.kext` dosyasını `EFI/OC/Kexts/` içine kopyala, `config.plist` → `Kernel → Add` bölümüne
   `config-snippet.plist` içindeki girdiyi ekle.
3. boot-args'a ` n4xprobe=1` ekle. Başka bir RDNA4 sürücüsü varsa bu tek açılış için kapat.
4. Yeniden başlat, Terminal'de kit klasöründe `./n4x_collect.sh` çalıştır (şifre gerekmez).
5. Çıkan `n4x-report-<tarih>.tar.gz` dosyasını geri gönder.

Kaldırmak için: girdiyi `Enabled = False` yap, `n4xprobe=1`'i sil, kext'i sil.
