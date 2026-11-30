#!/bin/sh
# Undo of STAGE B: Navi48Accel 0.0.13, Navi48Metal 137 (this Mac's signed copy), the original startup.py and the manifest as it was
# before stage B (kernel 0.0.982 stays), and the one-boot NVRAM switches armed again. Run with sudo, then restart.
set -eu
[ "$(id -u)" = 0 ] || { echo "sudo ile calistir: sudo sh $0"; exit 1; }
B=$HOME/rdna4-build
BK=$B/backup/preB
[ -d "$B/backup/Navi48Accel-0.0.13.kext" ] && [ -d "$B/backup/Navi48Metal-137.bundle" ] && [ -f "$BK/startup.py" ] && [ -f "$BK/manifest.json" ] || { echo "yedekler eksik"; exit 1; }
K=/Library/Extensions/Navi48Accel.kext; D=/Library/GPUBundles/Navi48Metal.bundle
S=/usr/local/navi48/desktop/startup.py; M=/usr/local/navi48/desktop/manifest.json
rm -rf "$K"; cp -R "$B/backup/Navi48Accel-0.0.13.kext" "$K"; chown -R 0:0 "$K"; chmod -R go-w "$K"; chmod -R a+rX "$K"; xattr -cr "$K"
rm -rf "$D"; cp -R "$B/backup/Navi48Metal-137.bundle" "$D"; chown -R 0:0 "$D"; chmod -R go-w "$D"; chmod -R a+rX "$D"
cp -p "$BK/startup.py" "$S"; chown 0:0 "$S"; chmod 755 "$S"
cp -p "$BK/manifest.json" "$M"; chown 0:0 "$M"; chmod 644 "$M"
/usr/bin/perl "$B/r982b/check-manifest.pl" "$M" "" || echo "UYARI: liste dosyalarla uyusmuyor"
/usr/bin/kmutil load -p "$K" >/dev/null 2>&1 || true
N=/usr/sbin/nvram
$N navi48-nativeboot=1; $N navi48-bootrates=1; $N navi48-dp2boot=1
$N navi48-gfxcg=1; $N navi48-surfalign=1; $N navi48-gfxmax=1
$N navi48-idlex=680; $N navi48-gfxmin=1500
$N navi48-vcnhint=0x406407d0,0xa0000000
$N -s 2>/dev/null || true; /bin/sync
echo "geri alindi: Accel 0.0.13, Metal 137, eski startup.py ve liste; NVRAM anahtarlari kuruldu - simdi yeniden baslat"
