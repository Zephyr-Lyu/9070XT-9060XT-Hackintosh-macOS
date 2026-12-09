#!/bin/sh
# STAGE A: the kernel driver built from source, Navi48Bringup 0.0.982 (= 0.0.976 source + the final reset of 0.0.977 re-created from
# 0.0.981 + navi48-appvram, default: an application may use the whole VRAM + the accelerator lookup that accepts the nub as any
# parent). Nothing under /Library changes except the desktop service's manifest (the driver identity it expects).
# Run with sudo, then restart.            Undo: sudo sh ~/rdna4-build/r982/rollback-982.sh
set -eu
[ "$(id -u)" = 0 ] || { echo "sudo ile calistir: sudo sh $0"; exit 1; }
B=$HOME/rdna4-build
NEW=$B/r982/Navi48Bringup.kext
BK=$B/backup/pre982
PB=/usr/libexec/PlistBuddy
M=/usr/local/navi48/desktop/manifest.json
uuid_of() { /usr/bin/otool -l "$1" | /usr/bin/awk '/LC_UUID/ {f=1} f && /uuid/ {print toupper($2); exit}'; }
sha_of() { /usr/bin/shasum -a 256 "$1" | cut -d' ' -f1; }
[ "$($PB -c 'Print :CFBundleVersion' "$NEW/Contents/Info.plist")" = 0.0.982 ] || { echo "yeni kext 0.0.982 degil, durdum"; exit 1; }
NU=$(uuid_of "$NEW/Contents/MacOS/Navi48Bringup"); [ ${#NU} = 36 ] || { echo "yeni kextin UUID'si okunamadi, durdum"; exit 1; }
# 1. the OpenCore EFI partition that holds the driver
REL=EFI/OC/Kexts/Navi48Bringup.kext
E=""
for dev in $(/usr/sbin/diskutil list | /usr/bin/awk '$2 == "EFI" {print $NF}'); do
  /usr/sbin/diskutil mount "$dev" >/dev/null 2>&1 || continue
  mp=$(/usr/sbin/diskutil info "$dev" | /usr/bin/sed -n 's/^ *Mount Point: *//p')
  [ -n "$mp" ] && [ -f "$mp/$REL/Contents/MacOS/Navi48Bringup" ] && { E="$mp"; break; }
done
[ -n "$E" ] || { echo "OpenCore EFI'sinde Navi48Bringup.kext bulunamadi, durdum"; exit 1; }
T="$E/$REL"
CUR=$(sha_of "$T/Contents/MacOS/Navi48Bringup")
case "$CUR" in
  "$(sha_of "$B/vram/Navi48Bringup.orig")"|"$(sha_of "$B/vram/Navi48Bringup.vram")") ;;
  "$(sha_of "$NEW/Contents/MacOS/Navi48Bringup")") echo "0.0.982 zaten kurulu"; exit 0 ;;
  *) echo "EFI'deki surucu taninan bir 0.0.981 degil ($CUR), hicbir sey degistirmedim"; exit 1 ;;
esac
# 2. backups (once): the EFI kext as it is now, config.plist, the manifest. On the EFI too, so they survive without this folder.
if [ ! -d "$BK" ]; then
  mkdir -p "$BK"
  cp -R "$T" "$BK/Navi48Bringup.kext"
  cp -p "$E/EFI/OC/config.plist" "$BK/config.plist"
  cp -p "$M" "$BK/manifest.json"
fi
[ "$(sha_of "$BK/Navi48Bringup.kext/Contents/MacOS/Navi48Bringup")" = "$CUR" ] || { echo "yedek, EFI'deki surucuyle ayni degil ($BK); durdum"; exit 1; }
[ -d "$E/EFI/OC/Navi48Bringup-pre982.kext" ] || cp -R "$T" "$E/EFI/OC/Navi48Bringup-pre982.kext"
[ -f "$E/EFI/OC/config.before-982.plist" ] || cp -p "$E/EFI/OC/config.plist" "$E/EFI/OC/config.before-982.plist"
# 3. the new kext, whole (as the 0.0.976 package was: Info.plist, the binary, its ad-hoc seal): copied beside the old one and
#    verified first, then exchanged
STG="$E/EFI/OC/Navi48Bringup-982.staging"
rm -rf "$STG"; cp -R "$NEW" "$STG"; /bin/sync
[ "$(sha_of "$STG/Contents/MacOS/Navi48Bringup")" = "$(sha_of "$NEW/Contents/MacOS/Navi48Bringup")" ] && /usr/bin/cmp -s "$STG/Contents/Info.plist" "$NEW/Contents/Info.plist" || { rm -rf "$STG"; echo "kopya dogrulanamadi, hicbir sey degismedi"; exit 1; }
rm -rf "$T"; mv "$STG" "$T"; /bin/sync
[ "$(sha_of "$T/Contents/MacOS/Navi48Bringup")" = "$(sha_of "$NEW/Contents/MacOS/Navi48Bringup")" ] || { rm -rf "$T"; cp -R "$BK/Navi48Bringup.kext" "$T"; /bin/sync; echo "yerlestirme dogrulanamadi: eski surucu geri kondu"; exit 1; }
# 4. the desktop service's manifest: the driver identity it expects (version + UUID), what RDNA4 Install writes for a kext.
#    ONE line of the text is replaced: the file is NOT re-encoded (the service relies on the order of the "drivers" entries).
/usr/bin/perl -e 'my ($m, $u) = @ARGV; local $/; open my $f, "<", $m or die; my $t = <$f>; close $f;
  my $n = ($t =~ s/("com\.navi48\.bringup": \[")[^"]+(", ")[0-9A-Fa-f-]{36}("\])/${1}0.0.982${2}$u$3/g);
  die "manifest: expected exactly one com.navi48.bringup entry, found $n\n" unless $n == 1;
  open my $o, ">", "$m.tmp" or die; print $o $t; close $o;' "$M" "$NU"
/usr/bin/perl -MJSON::PP -e 'local $/; open F, $ARGV[0] or die; my $j = JSON::PP->new->decode(<F>);
  die "manifest check failed\n" unless $j->{drivers}{"com.navi48.bringup"}[0] eq "0.0.982" && $j->{drivers}{"com.navi48.bringup"}[1] eq $ARGV[1];' "$M.tmp" "$NU"
chown 0:0 "$M.tmp"; chmod 644 "$M.tmp"; mv -f "$M.tmp" "$M"
echo "EFI:      $T  ->  0.0.982 ($NU)"
echo "manifest: surucu kimligi guncellendi"
echo "yedekler: $BK  ve  $E/EFI/OC/Navi48Bringup-pre982.kext"
echo "Simdi yeniden baslat (iki monitor bagli olsun)."
