#!/bin/sh
# Navi48Bringup 0.0.984 = 0.0.983 + the temperature reading (edge / hot spot / memory / fan / power) is admitted INSIDE an open
# hardware-video window too (thermal-window; boot-arg navi48-thermal-window=0 turns it off). Replaces the kext on the ACTIVE OpenCore
# EFI (found by its partition UUID, never by disk number) and one line of the desktop service's manifest. Run as root, then restart.
# Undo: rollback-984.sh
set -eu
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
B=$HOME/rdna4-build
NEW=$B/r984/Navi48Bringup.kext
OLD=$B/r983/Navi48Bringup.kext
BK=$B/backup/pre984
PB=/usr/libexec/PlistBuddy
M=/usr/local/navi48/desktop/manifest.json
EFIUUID=<YOUR-EFI-PARTITION-UUID>   # APS-SL3N-128: the EFI OpenCore boots from (SMCNavi48GPU, OC logs)
uuid_of() { /usr/bin/otool -l "$1" | /usr/bin/awk '/LC_UUID/ {f=1} f && /uuid/ {print toupper($2); exit}'; }
sha_of() { /usr/bin/shasum -a 256 "$1" | cut -d' ' -f1; }
die() { echo "DURDUM: $*"; exit 1; }
[ "$($PB -c 'Print :CFBundleVersion' "$NEW/Contents/Info.plist")" = 0.0.984 ] || die "yeni kext 0.0.984 degil"
NU=$(uuid_of "$NEW/Contents/MacOS/Navi48Bringup"); [ ${#NU} = 36 ] || die "yeni kextin UUID'si okunamadi"
/usr/bin/codesign --verify --strict "$NEW" || die "yeni kextin muhru dogrulanamadi"
/usr/bin/perl "$B/r982b/check-manifest.pl" "$M" "" >/dev/null || die "su anki liste dosyalarla uyusmuyor (baslangic durumu tutarsiz)"
# 1. the OpenCore EFI partition that holds the driver
REL=EFI/OC/Kexts/Navi48Bringup.kext
DEV=$(/usr/sbin/diskutil info "$EFIUUID" 2>/dev/null | /usr/bin/awk '/Device Identifier:/ {print $3}')
[ -n "$DEV" ] || die "etkin EFI bolumu ($EFIUUID) bulunamadi"
/usr/sbin/diskutil mount "$DEV" >/dev/null 2>&1 || true
E=$(/usr/sbin/diskutil info "$DEV" | /usr/bin/sed -n 's/^ *Mount Point: *//p')
[ -n "$E" ] && [ -f "$E/$REL/Contents/MacOS/Navi48Bringup" ] || die "etkin EFI'de ($DEV) Navi48Bringup.kext yok"
[ -d "$E/EFI/OC/Kexts/SMCNavi48GPU.kext" ] || die "$DEV etkin EFI gibi gorunmuyor (SMCNavi48GPU yok)"
echo "etkin EFI: $DEV -> $E"
T="$E/$REL"
CUR=$(sha_of "$T/Contents/MacOS/Navi48Bringup")
case "$CUR" in
  "$(sha_of "$OLD/Contents/MacOS/Navi48Bringup")") ;;
  "$(sha_of "$NEW/Contents/MacOS/Navi48Bringup")") echo "0.0.984 zaten kurulu"; exit 0 ;;
  *) die "EFI'deki surucu 0.0.983 degil ($CUR), hicbir sey degistirmedim" ;;
esac
free=$(/bin/df -k "$E" | /usr/bin/awk 'NR == 2 {print $4}')
[ "${free:-0}" -ge 40000 ] || die "EFI bolumunde yer az (${free:-?} KB bos)"
# 2. backups (once): the EFI kext as it is now and the manifest; a copy of the kext stays on the EFI too
if [ ! -d "$BK" ]; then
  mkdir -p "$BK"
  cp -R "$T" "$BK/Navi48Bringup.kext"
  cp -p "$M" "$BK/manifest.json"
fi
[ "$(sha_of "$BK/Navi48Bringup.kext/Contents/MacOS/Navi48Bringup")" = "$CUR" ] || die "yedek, EFI'deki surucuyle ayni degil ($BK)"
[ -d "$E/EFI/OC/Navi48Bringup-pre984.kext" ] || cp -R "$T" "$E/EFI/OC/Navi48Bringup-pre984.kext"
# 3. the new kext: copied beside the old one and verified first, then exchanged
STG="$E/EFI/OC/Navi48Bringup-984.staging"
rm -rf "$STG"; cp -R "$NEW" "$STG"; /bin/sync
[ "$(sha_of "$STG/Contents/MacOS/Navi48Bringup")" = "$(sha_of "$NEW/Contents/MacOS/Navi48Bringup")" ] && /usr/bin/cmp -s "$STG/Contents/Info.plist" "$NEW/Contents/Info.plist" || { rm -rf "$STG"; die "kopya dogrulanamadi, hicbir sey degismedi"; }
restore() { rm -rf "$T"; cp -R "$BK/Navi48Bringup.kext" "$T"; /bin/sync; cp -p "$BK/manifest.json" "$M"; chown 0:0 "$M"; chmod 644 "$M"; rm -f "$M.tmp"; }
ok=0
trap '[ "$ok" = 1 ] || { restore; echo "HATA: eski surucu (0.0.983) ve eski liste geri kondu"; }' EXIT
rm -rf "$T"; mv "$STG" "$T"; /bin/sync
[ "$(sha_of "$T/Contents/MacOS/Navi48Bringup")" = "$(sha_of "$NEW/Contents/MacOS/Navi48Bringup")" ] || exit 1
# 4. the manifest: ONE line of the text is replaced (never re-encoded: the service relies on the order of "drivers")
/usr/bin/perl -e 'my ($m, $u) = @ARGV; local $/; open my $f, "<", $m or die; my $t = <$f>; close $f;
  my $n = ($t =~ s/("com\.navi48\.bringup": \[")[^"]+(", ")[0-9A-Fa-f-]{36}("\])/${1}0.0.984${2}$u$3/g);
  die "manifest: expected exactly one com.navi48.bringup entry, found $n\n" unless $n == 1;
  open my $o, ">", "$m.tmp" or die; print $o $t; close $o;' "$M" "$NU"
/usr/bin/perl -MJSON::PP -e 'local $/; open F, $ARGV[0] or die; my $j = JSON::PP->new->decode(<F>);
  die "manifest check failed\n" unless $j->{drivers}{"com.navi48.bringup"}[0] eq "0.0.984" && $j->{drivers}{"com.navi48.bringup"}[1] eq $ARGV[1];' "$M.tmp" "$NU"
/usr/bin/perl "$B/r982b/check-manifest.pl" "$M.tmp" "" >/dev/null
chown 0:0 "$M.tmp"; chmod 644 "$M.tmp"; mv -f "$M.tmp" "$M"
ok=1
echo "KURULDU: $T -> 0.0.984 ($NU); liste guncel; yedekler: $BK ve $E/EFI/OC/Navi48Bringup-pre984.kext"
echo "Simdi yeniden baslat (iki monitor bagli olsun)."
