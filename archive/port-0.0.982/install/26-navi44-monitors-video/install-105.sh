#!/bin/sh
# Kernel 0.1.5 (WD EFI) + RDNA4FB 0.0.33 (/L/E) + their manifest lines (25 Nov 2026). The build that goes into tester package rc4n.
# On the RX 9070 XT with the qualified 4K monitor both must behave like 0.1.3 / 0.0.31 (regression test); new code paths stay off
# (NVRAM navi48-mainrates absent; the generic HiDPI sizes apply only to an unqualified main monitor). Run as root, Allow RDNA4FB in
# Privacy & Security if asked, restart.   Undo: rollback-105.sh
set -eu
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
B=$HOME/rdna4-build; S=$B/navi44/stage105; BK=$B/backup/pre105; M=/usr/local/navi48/desktop/manifest.json; X=/Library/Extensions
NK=$S/Navi48Bringup.kext; NF=$S/RDNA4FB.kext; TF=$X/RDNA4FB.kext
die() { echo "DURDUM: $*"; exit 1; }
sha_of() { /usr/bin/shasum -a 256 "$1" | cut -d' ' -f1; }
uuid_of() { /usr/bin/otool -l "$1" | /usr/bin/awk '/LC_UUID/ {f=1} f && /uuid/ {print toupper($2); exit}'; }
OLDK=8cac7d227b8c0c4705d83b5391f5b217fc15b0bf0a908576cacde10c9b03be43
NEWK=a079e0b0d60620709bfb54eddd7e1822254d6fc5720f15c4be2a23d7a48ebed8
OLDF=ad6213f7a4e61c4ce88c894acb8f9434e43a67d9f1a7a75d6eeebd2d1ac3b9cf
NEWF=f6abd6affa2e64abcb9a30893433f6ff1750af18d18535f08b7651d41806d9d0
[ "$(sha_of "$NK/Contents/MacOS/Navi48Bringup")" = "$NEWK" ] || die "yeni cekirdek derlenen degil"
[ "$(sha_of "$NF/Contents/MacOS/RDNA4FB")" = "$NEWF" ] || die "yeni RDNA4FB derlenen degil"
[ "$(/usr/libexec/PlistBuddy -c 'Print :CFBundleVersion' "$NK/Contents/Info.plist")" = 0.1.5 ] || die "cekirdek 0.1.5 degil"
[ "$(/usr/libexec/PlistBuddy -c 'Print :CFBundleVersion' "$NF/Contents/Info.plist")" = 0.0.33 ] || die "RDNA4FB 0.0.33 degil"
/usr/bin/codesign --verify --strict "$NK" || die "muhur: $NK"; /usr/bin/codesign --verify --strict "$NF" || die "muhur: $NF"
NUK=$(uuid_of "$NK/Contents/MacOS/Navi48Bringup"); NUF=$(uuid_of "$NF/Contents/MacOS/RDNA4FB"); [ ${#NUK} = 36 ] && [ ${#NUF} = 36 ] || die "UUID okunamadi"
/usr/bin/perl "$B/r982b/check-manifest.pl" "$M" "" >/dev/null || die "su anki liste dosyalarla uyusmuyor"
U=<YOUR-EFI-PARTITION-UUID>
dev=$(/usr/sbin/diskutil info "$U" | /usr/bin/awk '/Device Identifier/{print $3}'); /usr/sbin/diskutil mount "$dev" >/dev/null 2>&1 || true
E=$(/usr/sbin/diskutil info "$dev" | /usr/bin/sed -n 's/^ *Mount Point: *//p'); [ -n "$E" ] || die "WD EFI yok"
T="$E/EFI/OC/Kexts/Navi48Bringup.kext"
[ "$(sha_of "$T/Contents/MacOS/Navi48Bringup")" = "$OLDK" ] || die "EFI'deki cekirdek 0.1.3 degil, hicbir sey degistirmedim"
[ "$(sha_of "$TF/Contents/MacOS/RDNA4FB")" = "$OLDF" ] || die "kurulu RDNA4FB 0.0.31 degil, hicbir sey degistirmedim"
free=$(/bin/df -k "$E" | /usr/bin/awk 'NR == 2 {print $4}'); [ "${free:-0}" -ge 25000 ] || die "EFI'de yer az"
OLDPL=$(sha_of "$TF/Contents/Info.plist")
if [ ! -d "$BK" ]; then mkdir -p "$BK"; cp -R "$T" "$BK/Navi48Bringup.kext"; cp -Rp "$TF" "$BK/RDNA4FB.kext"; cp -p "$M" "$BK/manifest.json"; fi
[ "$(sha_of "$BK/Navi48Bringup.kext/Contents/MacOS/Navi48Bringup")" = "$OLDK" ] || die "cekirdek yedegi kurulu olanla ayni degil"
[ "$(sha_of "$BK/RDNA4FB.kext/Contents/MacOS/RDNA4FB")" = "$OLDF" ] || die "RDNA4FB yedegi kurulu olanla ayni degil"
restore() { rm -rf "$T" "$TF"; cp -R "$BK/Navi48Bringup.kext" "$T"; cp -Rp "$BK/RDNA4FB.kext" "$TF"; cp -p "$BK/manifest.json" "$M"; rm -f "$M.tmp"; /bin/sync; }
ok=0; trap '[ "$ok" = 1 ] || { restore; echo "HATA: eski cekirdek (0.1.3), eski RDNA4FB (0.0.31) ve eski liste geri kondu"; }' EXIT
STG="$E/EFI/OC/Navi48Bringup-105.staging"; rm -rf "$STG"; cp -R "$NK" "$STG"; /bin/sync
[ "$(sha_of "$STG/Contents/MacOS/Navi48Bringup")" = "$NEWK" ] && /usr/bin/cmp -s "$STG/Contents/Info.plist" "$NK/Contents/Info.plist" || exit 1
STF=$X/.RDNA4FB-033.staging; rm -rf "$STF"; cp -R "$NF" "$STF"; chown -R 0:0 "$STF"; chmod -R go-w "$STF"
[ "$(sha_of "$STF/Contents/MacOS/RDNA4FB")" = "$NEWF" ] || exit 1
rm -rf "$T"; mv "$STG" "$T"; rm -rf "$TF"; mv "$STF" "$TF"; /bin/sync
NEWPL=$(sha_of "$TF/Contents/Info.plist")
/usr/bin/perl -e 'my ($m,$uk,$uf,$ob,$nb,$op,$np)=@ARGV; local $/; open my $f,"<",$m or die; my $t=<$f>; close $f;
  my $n=($t =~ s/("com\.navi48\.bringup": \[")[^"]+(", ")[0-9A-Fa-f-]{36}("\])/${1}0.1.5${2}$uk$3/g); die "bringup entry $n\n" unless $n==1;
  $n=($t =~ s/("com\.hackintosh\.RDNA4FB": \[")[^"]+(", ")[0-9A-Fa-f-]{36}("\])/${1}0.0.33${2}$uf$3/g); die "fb entry $n\n" unless $n==1;
  $n=($t =~ s/$ob/$nb/g); die "fb binary hash $n\n" unless $n==1;
  if ($op ne $np) { $n=($t =~ s/$op/$np/g); die "fb plist hash $n\n" unless $n==1; }
  open my $o,">","$m.tmp" or die; print $o $t; close $o;' "$M" "$NUK" "$NUF" "$OLDF" "$NEWF" "$OLDPL" "$NEWPL"
/usr/bin/perl "$B/r982b/check-manifest.pl" "$M.tmp" "" >/dev/null || exit 1
chown 0:0 "$M.tmp"; chmod 644 "$M.tmp"; mv -f "$M.tmp" "$M"; ok=1
echo "KURULDU: cekirdek 0.1.5 ($NUK) EFI'de, RDNA4FB 0.0.33 ($NUF), liste guncel. Yedek: $BK"
echo "== kmutil:"; /usr/bin/kmutil load -p "$TF" 2>&1 | tail -3 || true
