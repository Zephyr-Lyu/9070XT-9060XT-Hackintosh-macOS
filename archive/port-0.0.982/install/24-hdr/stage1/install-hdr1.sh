#!/bin/sh
# HDR stage 1 (24 Nov 2026): RDNA4FB 0.0.27 = 0.0.26 + HDR capability (src/hdrcaps.hpp; patch rdna4fb-0.0.26-to-0.0.27.patch).
# Replaces /Library/Extensions/RDNA4FB.kext and its three manifest lines, then sets NVRAM rdna4-hdr (argument, default 31 = all
# stage-1 parts; 0 = installed but switched off = the 0.0.26 behaviour). Nothing on the DisplayPort link changes in stage 1.
# Run as root, then the user Allows the extension (Privacy & Security), then restart.   Undo: rollback-hdr1.sh
set -eu
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
SW=${1:-31}
case "$SW" in ''|*[!0-9]*) echo "DURDUM: anahtar sayi olmali"; exit 1;; esac
B=$HOME/rdna4-build; NEW=$B/hdr/stage1/RDNA4FB.kext; T=/Library/Extensions/RDNA4FB.kext; BK=$B/backup/preHDR1
M=/usr/local/navi48/desktop/manifest.json
die() { echo "DURDUM: $*"; exit 1; }
sha_of() { /usr/bin/shasum -a 256 "$1" | cut -d' ' -f1; }
uuid_of() { /usr/bin/otool -l "$1" | /usr/bin/awk '/LC_UUID/ {f=1} f && /uuid/ {print toupper($2); exit}'; }
OLDBIN=c65fb875910429eaa4c60c4289e4b3549c711411ef1e92c688eba1fceffbf860
NEWBIN_EXPECTED=72e446ebdc5bc6471c1771a123e306dc631eb06cbb4dd4bb62b4633625d19142
[ "$(/usr/libexec/PlistBuddy -c 'Print :CFBundleVersion' "$NEW/Contents/Info.plist")" = 0.0.27 ] || die "yeni kext 0.0.27 degil"
[ "$(sha_of "$NEW/Contents/MacOS/RDNA4FB")" = "$NEWBIN_EXPECTED" ] || die "yeni kextin ikili dosyasi derlenen degil"
/usr/bin/codesign --verify --strict "$NEW" || die "yeni kextin muhru dogrulanamadi"
NU=$(uuid_of "$NEW/Contents/MacOS/RDNA4FB"); [ ${#NU} = 36 ] || die "UUID okunamadi"
/usr/bin/perl "$B/r982b/check-manifest.pl" "$M" "" >/dev/null || die "su anki liste dosyalarla uyusmuyor"
CUR=$(sha_of "$T/Contents/MacOS/RDNA4FB")
if [ "$CUR" = "$NEWBIN_EXPECTED" ]; then echo "0.0.27 zaten kurulu"; else
[ "$CUR" = "$OLDBIN" ] || die "kurulu RDNA4FB 0.0.26 degil ($CUR), hicbir sey degistirmedim"
OLDPL=$(sha_of "$T/Contents/Info.plist")
if [ ! -d "$BK" ]; then mkdir -p "$BK"; cp -Rp "$T" "$BK/RDNA4FB.kext"; cp -p "$M" "$BK/manifest.json"; fi
[ "$(sha_of "$BK/RDNA4FB.kext/Contents/MacOS/RDNA4FB")" = "$OLDBIN" ] || die "yedek kurulu surucuyle ayni degil"
restore() { rm -rf "$T"; cp -Rp "$BK/RDNA4FB.kext" "$T"; cp -p "$BK/manifest.json" "$M"; rm -f "$M.tmp"; /bin/sync; }
ok=0; trap '[ "$ok" = 1 ] || { restore; echo "HATA: eski RDNA4FB (0.0.26) ve eski liste geri kondu"; }' EXIT
STG=/Library/Extensions/.RDNA4FB-027.staging; rm -rf "$STG"; cp -R "$NEW" "$STG"; chown -R 0:0 "$STG"; chmod -R go-w "$STG"
[ "$(sha_of "$STG/Contents/MacOS/RDNA4FB")" = "$NEWBIN_EXPECTED" ] || exit 1
rm -rf "$T"; mv "$STG" "$T"; /bin/sync
NEWBIN=$(sha_of "$T/Contents/MacOS/RDNA4FB"); NEWPL=$(sha_of "$T/Contents/Info.plist")
/usr/bin/perl -e 'my ($m,$u,$ob,$nb,$op,$np)=@ARGV; local $/; open my $f,"<",$m or die; my $t=<$f>; close $f;
  my $n=($t =~ s/("com\.hackintosh\.RDNA4FB": \[")[^"]+(", ")[0-9A-Fa-f-]{36}("\])/${1}0.0.27${2}$u$3/g); die "driver entry $n\n" unless $n==1;
  $n=($t =~ s/$ob/$nb/g); die "binary hash $n\n" unless $n==1; $n=($t =~ s/$op/$np/g); die "plist hash $n\n" unless $n==1;
  open my $o,">","$m.tmp" or die; print $o $t; close $o;' "$M" "$NU" "$OLDBIN" "$NEWBIN" "$OLDPL" "$NEWPL"
/usr/bin/perl "$B/r982b/check-manifest.pl" "$M.tmp" "" >/dev/null || exit 1
chown 0:0 "$M.tmp"; chmod 644 "$M.tmp"; mv -f "$M.tmp" "$M"; ok=1
echo "KURULDU: $T -> 0.0.27 ($NU); liste guncel; yedek: $BK"
fi
if [ "$SW" = 0 ]; then /usr/sbin/nvram -d rdna4-hdr 2>/dev/null || true; echo "HDR anahtari: kapali (rdna4-hdr silindi)";
else /usr/sbin/nvram rdna4-hdr="$SW"; echo "HDR anahtari: rdna4-hdr=$(/usr/sbin/nvram rdna4-hdr | cut -f2)"; fi
echo "== kmutil:"; /usr/bin/kmutil load -p "$T" 2>&1 | tail -5 || true
