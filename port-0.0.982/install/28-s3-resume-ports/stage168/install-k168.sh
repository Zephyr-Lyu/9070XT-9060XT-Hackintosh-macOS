#!/bin/sh
# Kernel 0.1.67 on the WD EFI + its manifest line (28 Nov 2026): 0.1.66 + the VCN57 DCF record follows the DCF policy pinned after an S3 resume (160 Hz round after a video).
# Expects 0.1.66 on the EFI (RDNA4FB 0.0.40 / Navi48Accel 0.0.19 stay). Undo: rollback-k168.sh (-> 0.1.66)
set -eu
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
B=$HOME/rdna4-build; S=$B/navi44/stage168; BK=$B/backup/preK168; M=/usr/local/navi48/desktop/manifest.json
NK=$S/Navi48Bringup.kext
die() { echo "DURDUM: $*"; exit 1; }
sha_of() { /usr/bin/shasum -a 256 "$1" | cut -d' ' -f1; }
uuid_of() { /usr/bin/otool -l "$1" | /usr/bin/awk '/LC_UUID/ {f=1} f && /uuid/ {print toupper($2); exit}'; }
OLDK=a08491d52a35410d5556d54e05cea3953a225fd64d00916eeeeb0291bab812e4
NEWK=1d6372563909e366b1aa6522358c6bd9d0c3c0af6f5c0ef42b2818e01f40ef07
[ "$(sha_of "$NK/Contents/MacOS/Navi48Bringup")" = "$NEWK" ] || die "yeni cekirdek derlenen degil"
[ "$(/usr/libexec/PlistBuddy -c 'Print :CFBundleVersion' "$NK/Contents/Info.plist")" = 0.1.67 ] || die "cekirdek 0.1.67 degil"
/usr/bin/codesign --verify --strict "$NK" || die "muhur: $NK"
NUK=$(uuid_of "$NK/Contents/MacOS/Navi48Bringup"); [ ${#NUK} = 36 ] || die "UUID okunamadi"
/usr/bin/perl "$B/r982b/check-manifest.pl" "$M" "" >/dev/null || die "su anki liste dosyalarla uyusmuyor"
U=<YOUR-EFI-PARTITION-UUID>
dev=$(/usr/sbin/diskutil info "$U" | /usr/bin/awk '/Device Identifier/{print $3}'); /usr/sbin/diskutil mount "$dev" >/dev/null 2>&1 || true
E=$(/usr/sbin/diskutil info "$dev" | /usr/bin/sed -n 's/^ *Mount Point: *//p'); [ -n "$E" ] || die "WD EFI yok"
T="$E/EFI/OC/Kexts/Navi48Bringup.kext"
[ "$(sha_of "$T/Contents/MacOS/Navi48Bringup")" = "$OLDK" ] || die "EFI'deki cekirdek 0.1.66 degil, hicbir sey degistirmedim"
free=$(/bin/df -k "$E" | /usr/bin/awk 'NR == 2 {print $4}'); [ "${free:-0}" -ge 25000 ] || die "EFI'de yer az"
if [ ! -d "$BK" ]; then mkdir -p "$BK"; cp -R "$T" "$BK/Navi48Bringup.kext"; cp -p "$M" "$BK/manifest.json"; fi
[ "$(sha_of "$BK/Navi48Bringup.kext/Contents/MacOS/Navi48Bringup")" = "$OLDK" ] || die "yedek kurulu cekirdekle ayni degil"
restore() { /bin/rm -rf "$T"; cp -R "$BK/Navi48Bringup.kext" "$T"; cp -p "$BK/manifest.json" "$M"; /bin/rm -f "$M.tmp"; /bin/sync; }
ok=0; trap '[ "$ok" = 1 ] || { restore; echo "HATA: eski cekirdek (0.1.66) ve eski liste geri kondu"; }' EXIT
STG="$E/EFI/OC/Navi48Bringup-168.staging"; /bin/rm -rf "$STG"; cp -R "$NK" "$STG"; /bin/sync
[ "$(sha_of "$STG/Contents/MacOS/Navi48Bringup")" = "$NEWK" ] && /usr/bin/cmp -s "$STG/Contents/Info.plist" "$NK/Contents/Info.plist" || exit 1
/bin/rm -rf "$T"; mv "$STG" "$T"; /bin/sync
/usr/bin/perl -e 'my ($m,$uk)=@ARGV; local $/; open my $f,"<",$m or die; my $t=<$f>; close $f;
  my $n=($t =~ s/("com\.navi48\.bringup": \[")[^"]+(", ")[0-9A-Fa-f-]{36}("\])/${1}0.1.67${2}$uk$3/g); die "bringup entry $n\n" unless $n==1;
  open my $o,">","$m.tmp" or die; print $o $t; close $o;' "$M" "$NUK"
/usr/bin/perl "$B/r982b/check-manifest.pl" "$M.tmp" "" >/dev/null || exit 1
chown 0:0 "$M.tmp"; chmod 644 "$M.tmp"; mv -f "$M.tmp" "$M"; ok=1
echo "KURULDU: cekirdek 0.1.67 ($NUK) EFI'de, liste guncel. Yedek: $BK"
