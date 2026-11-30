#!/bin/sh
# Back to the ORIGINAL rc4k stack and a native (accelerated, two-monitor) boot. Run with sudo, then restart.
#  1. Navi48Accel 0.0.13 back (the driver's desktop service checks every installed file against its manifest: a changed
#     accel kext = "installed stack changed" = no success receipt = the boot guard never verifies the boot).
#  2. The one-boot NVRAM switches armed again, exactly the installer's first-boot set (payload/defaults/navi48.nvram):
#     the guard zeroed them after the failed boot of 02:18, so the driver now starts without the native desktop.
set -eu
[ "$(id -u)" = 0 ] || { echo "sudo ile calistir: sudo sh $0"; exit 1; }
B=$HOME/rdna4-build/backup
[ -d "$B/Navi48Accel-0.0.13.kext" ] || { echo "0.0.13 yedegi yok"; exit 1; }
K=/Library/Extensions/Navi48Accel.kext
rm -rf "$K"; cp -R "$B/Navi48Accel-0.0.13.kext" "$K"; chown -R 0:0 "$K"; chmod -R go-w "$K"; chmod -R a+rX "$K"; xattr -cr "$K"
kmutil load -p "$K" >/dev/null 2>&1 || true
# every file of the stack must match the installer's manifest again
bad=$(/usr/bin/perl -MJSON::PP -e 'local $/; open F,"/usr/local/navi48/desktop/manifest.json"; my $m=decode_json(<F>); my $b=0;
  for my $f (keys %{$m->{installed_files}}) { my $h=`/usr/bin/shasum -a 256 "$f" 2>/dev/null`; $h=~s/ .*//s; $b++ if $h ne $m->{installed_files}{$f} } print $b')
[ "$bad" = 0 ] || { echo "UYARI: $bad dosya hala manifestle uyusmuyor; NVRAM'e dokunmadim"; exit 1; }
echo "surucu dosyalari orijinal (manifest: 0 fark)"
N=/usr/sbin/nvram
$N navi48-nativeboot=1; $N navi48-bootrates=1; $N navi48-dp2boot=1
$N navi48-gfxcg=1; $N navi48-surfalign=1; $N navi48-gfxmax=1
$N navi48-idlex=680; $N navi48-gfxmin=1500
$N navi48-vcnhint=0x406407d0,0xa0000000
al=$(/usr/local/navi48/python/bin/python3 -I -B /usr/local/navi48/nb/applist.py 2>/dev/null | /usr/bin/head -1)
case "$al" in ""|*[!0-9a-f,]*) echo "(erken uygulama listesi yazilmadi)";; *) $N navi48-applist="$al";; esac
$N -s 2>/dev/null || true; /bin/sync
echo "NVRAM anahtarlari kuruldu: $($N navi48-nativeboot | /usr/bin/tr '\t' '=')"
echo "Tamam - simdi yeniden baslat (iki monitor de bagli olsun)."
