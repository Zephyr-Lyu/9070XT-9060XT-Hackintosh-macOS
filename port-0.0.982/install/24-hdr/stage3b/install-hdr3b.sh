#!/bin/sh
# HDR stage 3b (24 Nov 2026): the 10-bit desktop, second try. Kernel 0.0.997 (install-k3b.sh), Metal 226 (r982d/install-metal.sh), then NVRAM
# rdna4-hdr (argument, default 255 = 10-bit on). With bit 128 set the switch is a ONE-BOOT TRIAL: a launchd job of this boot's successor
# writes rdna4-hdr=127 back as soon as RDNA4FB has read 255 and removes itself, so a restart always returns to the stage-2b state
# (HDR without 10-bit). keep-10bit.sh makes 255 permanent after a good trial.   Undo of everything: rollback-hdr3b.sh
set -eu
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
SW=${1:-255}
case "$SW" in ''|*[!0-9]*) echo "DURDUM: anahtar sayi olmali"; exit 1;; esac
B=$HOME/rdna4-build; S=$B/hdr/stage3b; P=/Library/LaunchDaemons/com.navi48.hdr10trial.plist
[ "$(/usr/libexec/PlistBuddy -c 'Print :CFBundleVersion' /Library/GPUBundles/Navi48Metal.bundle/Contents/Info.plist)" = 224 ] || { echo "DURDUM: kurulu Metal 224 degil"; exit 1; }
/bin/sh "$S/install-k3b.sh"
if ! /bin/sh "$B/r982d/install-metal.sh" 226 "$B/metal-build/in226/Navi48Metal.bundle" 224 "$B/backup/preHDR3bmetal"; then
  echo "HATA: Metal 226 kurulamadi; cekirdek de geri aliniyor"
  /bin/sh "$S/rollback-k3b.sh" || true
  exit 1
fi
rm -f "$P"
if [ $((SW & 128)) -ne 0 ]; then
  cp "$S/com.navi48.hdr10trial.plist" "$P"; chown 0:0 "$P"; chmod 644 "$P"
  /usr/bin/plutil -lint "$P" >/dev/null || { rm -f "$P"; echo "DURDUM: deneme isi yazilamadi, 10-bit ACILMADI (rdna4-hdr degismedi)"; exit 1; }
fi
/usr/sbin/nvram rdna4-hdr="$SW"
echo "HDR asama 3b KURULDU: cekirdek 0.0.997, Metal 226, rdna4-hdr=$(/usr/sbin/nvram rdna4-hdr | cut -f2)$([ -f "$P" ] && echo ' (TEK ACILISLIK deneme: sonraki acilis yine 127)')"
