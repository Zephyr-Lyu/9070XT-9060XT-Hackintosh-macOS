#!/bin/sh
# Arms the driver's one-boot NVRAM switches again (the installer's first-boot set, as recover-native.sh does) WITHOUT touching any file.
# For the case seen on 20 Nov 2026: a native boot was shut down before the boot guard verified it (about 40 s after the start), so the
# guard's record stayed "attempted", the switches stayed 0, and the next boots came up without the native desktop / accelerator
# ("Navi48,NativeBoot" = "off" or "failed:needs-native"). Nothing is armed unless every installed file matches the manifest.
# Run as root, then restart (both monitors connected).
set -eu
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
/usr/bin/perl $HOME/rdna4-build/r982b/check-manifest.pl /usr/local/navi48/desktop/manifest.json "" >/dev/null || { echo "DURDUM: kurulu dosyalar listeyle uyusmuyor; NVRAM'e dokunmadim"; exit 1; }
NB=/usr/local/navi48/nb
N=/usr/sbin/nvram
$N navi48-nativeboot=1
[ -f "$NB/always-rates" ] && $N navi48-bootrates=1
[ -f "$NB/always-dp2" ] && $N navi48-dp2boot=1
[ -f "$NB/always-gfxcg" ] && $N navi48-gfxcg=1
[ -f "$NB/always-surfalign" ] && $N navi48-surfalign=1
[ -f "$NB/always-gfxmax" ] && $N navi48-gfxmax=1
for kv in idlex:always-idlex gfxmin:always-gfxmin vcnhint:always-vcnhint; do
  k=${kv%%:*}; f=$NB/${kv##*:}
  [ -f "$f" ] || continue
  v=$(/usr/bin/head -1 "$f" | /usr/bin/tr -d ' \t\r\n')
  case "$v" in ""|*[!0-9a-fx,]*) echo "($k: $f okunamadi, yazilmadi)";; *) $N navi48-$k="$v";; esac
done
if [ -f "$NB/always-applist" ]; then
  al=$(/usr/local/navi48/python/bin/python3 -I -B "$NB/applist.py" 2>/dev/null | /usr/bin/head -1)
  case "$al" in ""|*[!0-9a-f,]*) echo "(erken uygulama listesi yazilmadi)";; *) $N navi48-applist="$al";; esac
fi
$N -s 2>/dev/null || true; /bin/sync
echo "KURULDU: $($N navi48-nativeboot | /usr/bin/tr '\t' '=') $($N navi48-bootrates | /usr/bin/tr '\t' '=') $($N navi48-dp2boot | /usr/bin/tr '\t' '=') $($N navi48-idlex | /usr/bin/tr '\t' '=') $($N navi48-gfxmin | /usr/bin/tr '\t' '=')"
echo "Simdi yeniden baslat."
