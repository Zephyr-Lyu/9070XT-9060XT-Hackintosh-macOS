#!/bin/sh
# S3 step 0 (platform check) kit, written 25 Nov 2026 by WrongStack. NEVER run on a card.
#   kernel  0.1.11 (WD EFI)            = 0.1.10 + kernel-0.1.10-to-0.1.11-s3probe.patch
#   RDNA4FB 0.0.37 (/Library/Extensions) = 0.0.36 + rdna4fb-0.0.36-to-0.0.37-s3probe.patch
# Without NVRAM navi48-s3probe=1 both behave exactly like 0.1.10 / 0.0.36 (the vetoes stay). This script does NOT set that switch
# (arm-probe.sh does). Run as root, Allow RDNA4FB in Privacy & Security if asked, restart.   Undo: rollback-s0.sh
# Modelled on wrongstack/sleep/dark/stage110/install-k110.sh and navi44/stage111/install-fb36.sh.
set -eu
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
B=$HOME/rdna4-build; S=$B/wrongstack/sleep/s3/step0; BK=$S/backup; M=/usr/local/navi48/desktop/manifest.json
NK=$S/Navi48Bringup.kext; NF=$S/RDNA4FB.kext; TF=/Library/Extensions/RDNA4FB.kext
die() { echo "DURDUM: $*"; exit 1; }
sha_of() { /usr/bin/shasum -a 256 "$1" | cut -d' ' -f1; }
uuid_of() { /usr/bin/otool -l "$1" | /usr/bin/awk '/LC_UUID/ {f=1} f && /uuid/ {print toupper($2); exit}'; }
OLDK=341b3d2cab210a4a85df2aa63e5a24944bb9df974ad4ca22dc78c1b12ad8c7e2   # kernel 0.1.10
NEWK=5897f75af50342dbb6241ce52c67b95e8d821d105cb8f6026d559bffc1b05843   # kernel 0.1.11
OLDF=776613e8d41d93a0dcabf515d1594c631ebe7331ed7ab7468dc0d0fb1f67ebbe   # RDNA4FB 0.0.36
NEWF=ff69e8cd252ec5a696583f8956365fae7f85ad6b5c0ac866548fb9cc5e79386d   # RDNA4FB 0.0.37
# 1. the new files are the built ones
[ "$(sha_of "$NK/Contents/MacOS/Navi48Bringup")" = "$NEWK" ] || die "yeni cekirdek derlenen degil"
[ "$(/usr/libexec/PlistBuddy -c 'Print :CFBundleVersion' "$NK/Contents/Info.plist")" = 0.1.11 ] || die "cekirdek 0.1.11 degil"
[ "$(sha_of "$NF/Contents/MacOS/RDNA4FB")" = "$NEWF" ] || die "yeni RDNA4FB derlenen degil"
[ "$(/usr/libexec/PlistBuddy -c 'Print :CFBundleVersion' "$NF/Contents/Info.plist")" = 0.0.37 ] || die "RDNA4FB 0.0.37 degil"
/usr/bin/codesign --verify --strict "$NK" || die "muhur: $NK"
/usr/bin/codesign --verify --strict "$NF" || die "muhur: $NF"
NUK=$(uuid_of "$NK/Contents/MacOS/Navi48Bringup"); [ ${#NUK} = 36 ] || die "cekirdek UUID okunamadi"
NUF=$(uuid_of "$NF/Contents/MacOS/RDNA4FB"); [ ${#NUF} = 36 ] || die "RDNA4FB UUID okunamadi"
# 2. what is installed is what we expect (nothing is changed before all of these pass)
/usr/bin/perl "$B/r982b/check-manifest.pl" "$M" "" >/dev/null || die "su anki liste dosyalarla uyusmuyor"
[ "$(sha_of "$TF/Contents/MacOS/RDNA4FB")" = "$OLDF" ] || die "kurulu RDNA4FB 0.0.36 degil, hicbir sey degistirmedim"
U=<YOUR-EFI-PARTITION-UUID>
dev=$(/usr/sbin/diskutil info "$U" | /usr/bin/awk '/Device Identifier/{print $3}'); /usr/sbin/diskutil mount "$dev" >/dev/null 2>&1 || true
E=$(/usr/sbin/diskutil info "$dev" | /usr/bin/sed -n 's/^ *Mount Point: *//p'); [ -n "$E" ] || die "WD EFI yok"
T="$E/EFI/OC/Kexts/Navi48Bringup.kext"
[ "$(sha_of "$T/Contents/MacOS/Navi48Bringup")" = "$OLDK" ] || die "EFI'deki cekirdek 0.1.10 degil, hicbir sey degistirmedim"
free=$(/bin/df -k "$E" | /usr/bin/awk 'NR == 2 {print $4}'); [ "${free:-0}" -ge 25000 ] || die "EFI'de yer az"
# 3. backup (kept from the first run; a second run must find the same files in it)
if [ ! -d "$BK" ]; then
  mkdir -p "$BK"; cp -R "$T" "$BK/Navi48Bringup.kext"; cp -Rp "$TF" "$BK/RDNA4FB.kext"; cp -p "$M" "$BK/manifest.json"; /bin/sync
fi
[ "$(sha_of "$BK/Navi48Bringup.kext/Contents/MacOS/Navi48Bringup")" = "$OLDK" ] || die "yedekteki cekirdek 0.1.10 degil"
[ "$(sha_of "$BK/RDNA4FB.kext/Contents/MacOS/RDNA4FB")" = "$OLDF" ] || die "yedekteki RDNA4FB 0.0.36 degil"
[ -f "$BK/manifest.json" ] || die "yedekte liste yok"
OLDPL=$(sha_of "$TF/Contents/Info.plist")
restore() {
  /bin/rm -rf "$T"; cp -R "$BK/Navi48Bringup.kext" "$T"
  /bin/rm -rf "$TF"; cp -Rp "$BK/RDNA4FB.kext" "$TF"
  cp -p "$BK/manifest.json" "$M"; /bin/rm -f "$M.tmp"; /bin/sync
}
ok=0; trap '[ "$ok" = 1 ] || { restore; echo "HATA: cekirdek 0.1.10, RDNA4FB 0.0.36 ve eski liste geri kondu"; }' EXIT
# 4. kernel on the EFI (staging folder inside Kexts: rename in place on FAT)
STG="$E/EFI/OC/Kexts/Navi48Bringup-111.staging"; /bin/rm -rf "$STG"; cp -R "$NK" "$STG"; /bin/sync
[ "$(sha_of "$STG/Contents/MacOS/Navi48Bringup")" = "$NEWK" ] && /usr/bin/cmp -s "$STG/Contents/Info.plist" "$NK/Contents/Info.plist" || exit 1
/bin/rm -rf "$T"; mv "$STG" "$T"; /bin/sync
# 5. RDNA4FB
STF=/Library/Extensions/.RDNA4FB-037.staging; /bin/rm -rf "$STF"; cp -R "$NF" "$STF"; chown -R 0:0 "$STF"; chmod -R go-w "$STF"
[ "$(sha_of "$STF/Contents/MacOS/RDNA4FB")" = "$NEWF" ] || exit 1
/bin/rm -rf "$TF"; mv "$STF" "$TF"; /bin/sync
NEWPL=$(sha_of "$TF/Contents/Info.plist")
# 6. manifest: both driver lines, the RDNA4FB binary hash and its Info.plist hash; checked against the files before it replaces the old one
/usr/bin/perl -e 'my ($m,$uk,$uf,$ob,$nb,$op,$np)=@ARGV; local $/; open my $f,"<",$m or die; my $t=<$f>; close $f;
  my $n=($t =~ s/("com\.navi48\.bringup": \[")[^"]+(", ")[0-9A-Fa-f-]{36}("\])/${1}0.1.11${2}$uk$3/g); die "bringup entry $n\n" unless $n==1;
  $n=($t =~ s/("com\.hackintosh\.RDNA4FB": \[")[^"]+(", ")[0-9A-Fa-f-]{36}("\])/${1}0.0.37${2}$uf$3/g); die "fb entry $n\n" unless $n==1;
  $n=($t =~ s/$ob/$nb/g); die "fb binary hash $n\n" unless $n==1;
  if ($op ne $np) { $n=($t =~ s/$op/$np/g); die "fb plist hash $n\n" unless $n==1; }
  open my $o,">","$m.tmp" or die; print $o $t; close $o;' "$M" "$NUK" "$NUF" "$OLDF" "$NEWF" "$OLDPL" "$NEWPL"
/usr/bin/perl "$B/r982b/check-manifest.pl" "$M.tmp" "" >/dev/null || exit 1
chown 0:0 "$M.tmp"; chmod 644 "$M.tmp"; mv -f "$M.tmp" "$M"; /bin/sync; ok=1
echo "KURULDU: cekirdek 0.1.11 ($NUK) EFI'de, RDNA4FB 0.0.37 ($NUF), liste guncel. Yedek: $BK"
echo "NVRAM navi48-s3probe YAZILMADI: sonraki acilis normal acilis (0.1.10 / 0.0.36 davranisi). Simdi yeniden baslat."
echo "== kmutil:"; /usr/bin/kmutil load -p "$TF" 2>&1 | tail -3 || true
