#!/bin/sh
# RDNA4FB 0.0.25 = installed 0.0.23 (source rebuilt from the 0.0.24 tree without its DP51 blocks; same code) + two defaults: rdna4-modes=3
# and rdna4-hidpi=2 when neither NVRAM nor a boot-arg sets them (an explicit 0 still turns them off). Replaces /Library/Extensions/RDNA4FB.kext
# and the three lines of the desktop manifest that describe it. Run as root, then the user Allows the extension, then restart.   Undo: rollback-fb025.sh
set -eu
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
B=$HOME/rdna4-build; NEW=$B/fb025/out/RDNA4FB.kext; T=/Library/Extensions/RDNA4FB.kext; BK=$B/backup/preFB025
M=/usr/local/navi48/desktop/manifest.json
die() { echo "DURDUM: $*"; exit 1; }
sha_of() { /usr/bin/shasum -a 256 "$1" | cut -d' ' -f1; }
uuid_of() { /usr/bin/otool -l "$1" | /usr/bin/awk '/LC_UUID/ {f=1} f && /uuid/ {print toupper($2); exit}'; }
OLDBIN=e9dc950f0f41f62d4e667e213a96f302ed83e4ec06503f00b9583b324bc019ed
[ "$(/usr/libexec/PlistBuddy -c 'Print :CFBundleVersion' "$NEW/Contents/Info.plist")" = 0.0.25 ] || die "yeni kext 0.0.25 degil"
/usr/bin/codesign --verify --strict "$NEW" || die "yeni kextin muhru dogrulanamadi"
NU=$(uuid_of "$NEW/Contents/MacOS/RDNA4FB"); [ ${#NU} = 36 ] || die "UUID okunamadi"
/usr/bin/perl "$B/r982b/check-manifest.pl" "$M" "" >/dev/null || die "su anki liste dosyalarla uyusmuyor"
CUR=$(sha_of "$T/Contents/MacOS/RDNA4FB")
[ "$CUR" = "$(sha_of "$NEW/Contents/MacOS/RDNA4FB")" ] && { echo "0.0.25 zaten kurulu"; exit 0; }
[ "$CUR" = "$OLDBIN" ] || die "kurulu RDNA4FB 0.0.23 degil ($CUR), hicbir sey degistirmedim"
OLDPL=$(sha_of "$T/Contents/Info.plist")
if [ ! -d "$BK" ]; then mkdir -p "$BK"; cp -Rp "$T" "$BK/RDNA4FB.kext"; cp -p "$M" "$BK/manifest.json"; fi
[ "$(sha_of "$BK/RDNA4FB.kext/Contents/MacOS/RDNA4FB")" = "$OLDBIN" ] || die "yedek kurulu surucuyle ayni degil"
restore() { rm -rf "$T"; cp -Rp "$BK/RDNA4FB.kext" "$T"; cp -p "$BK/manifest.json" "$M"; rm -f "$M.tmp"; /bin/sync; }
ok=0; trap '[ "$ok" = 1 ] || { restore; echo "HATA: eski RDNA4FB (0.0.23) ve eski liste geri kondu"; }' EXIT
STG=/Library/Extensions/.RDNA4FB-025.staging; rm -rf "$STG"; cp -R "$NEW" "$STG"; chown -R 0:0 "$STG"; chmod -R go-w "$STG"
[ "$(sha_of "$STG/Contents/MacOS/RDNA4FB")" = "$(sha_of "$NEW/Contents/MacOS/RDNA4FB")" ] || exit 1
rm -rf "$T"; mv "$STG" "$T"; /bin/sync
NEWBIN=$(sha_of "$T/Contents/MacOS/RDNA4FB"); NEWPL=$(sha_of "$T/Contents/Info.plist")
/usr/bin/perl -e 'my ($m,$u,$ob,$nb,$op,$np)=@ARGV; local $/; open my $f,"<",$m or die; my $t=<$f>; close $f;
  my $n=($t =~ s/("com\.hackintosh\.RDNA4FB": \[")[^"]+(", ")[0-9A-Fa-f-]{36}("\])/${1}0.0.25${2}$u$3/g); die "driver entry $n\n" unless $n==1;
  $n=($t =~ s/$ob/$nb/g); die "binary hash $n\n" unless $n==1; $n=($t =~ s/$op/$np/g); die "plist hash $n\n" unless $n==1;
  open my $o,">","$m.tmp" or die; print $o $t; close $o;' "$M" "$NU" "$OLDBIN" "$NEWBIN" "$OLDPL" "$NEWPL"
/usr/bin/perl "$B/r982b/check-manifest.pl" "$M.tmp" "" >/dev/null || exit 1
chown 0:0 "$M.tmp"; chmod 644 "$M.tmp"; mv -f "$M.tmp" "$M"; ok=1
echo "KURULDU: $T -> 0.0.25 ($NU); liste guncel; yedek: $BK"
echo "== kmutil:"; /usr/bin/kmutil load -p "$T" 2>&1 | tail -5 || true
