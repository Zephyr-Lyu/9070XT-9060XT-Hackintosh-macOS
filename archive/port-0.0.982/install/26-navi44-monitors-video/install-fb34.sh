#!/bin/sh
# RDNA4FB 0.0.34 over 0.0.33 (25 Nov 2026): fixes the lost HiDPI sizes (0.0.33 sized the drawing aperture before it knew the panel size).
# Kernel 0.1.5 stays. Run as root, Allow RDNA4FB in Privacy & Security, restart. Undo to 0.0.31 + 0.1.3: stage105/rollback-105.sh
set -eu
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
B=$HOME/rdna4-build; S=$B/navi44/stage106; M=/usr/local/navi48/desktop/manifest.json; TF=/Library/Extensions/RDNA4FB.kext; NF=$S/RDNA4FB.kext
die() { echo "DURDUM: $*"; exit 1; }
sha_of() { /usr/bin/shasum -a 256 "$1" | cut -d' ' -f1; }
uuid_of() { /usr/bin/otool -l "$1" | /usr/bin/awk '/LC_UUID/ {f=1} f && /uuid/ {print toupper($2); exit}'; }
OLDF=f6abd6affa2e64abcb9a30893433f6ff1750af18d18535f08b7651d41806d9d0
NEWF=d40282c4ee3ee917ce379bfa979efa941bb36067b34b31a66720183cf08d5136
[ "$(sha_of "$NF/Contents/MacOS/RDNA4FB")" = "$NEWF" ] || die "yeni RDNA4FB derlenen degil"
[ "$(/usr/libexec/PlistBuddy -c 'Print :CFBundleVersion' "$NF/Contents/Info.plist")" = 0.0.34 ] || die "RDNA4FB 0.0.34 degil"
/usr/bin/codesign --verify --strict "$NF" || die "muhur"
NUF=$(uuid_of "$NF/Contents/MacOS/RDNA4FB"); [ ${#NUF} = 36 ] || die "UUID okunamadi"
/usr/bin/perl "$B/r982b/check-manifest.pl" "$M" "" >/dev/null || die "su anki liste dosyalarla uyusmuyor"
[ "$(sha_of "$TF/Contents/MacOS/RDNA4FB")" = "$OLDF" ] || die "kurulu RDNA4FB 0.0.33 degil, hicbir sey degistirmedim"
OLDPL=$(sha_of "$TF/Contents/Info.plist"); BK=$S/pre; rm -rf "$BK"; mkdir -p "$BK"; cp -Rp "$TF" "$BK/RDNA4FB.kext"; cp -p "$M" "$BK/manifest.json"
restore() { rm -rf "$TF"; cp -Rp "$BK/RDNA4FB.kext" "$TF"; cp -p "$BK/manifest.json" "$M"; rm -f "$M.tmp"; /bin/sync; }
ok=0; trap '[ "$ok" = 1 ] || { restore; echo "HATA: RDNA4FB 0.0.33 ve eski liste geri kondu"; }' EXIT
STF=/Library/Extensions/.RDNA4FB-034.staging; rm -rf "$STF"; cp -R "$NF" "$STF"; chown -R 0:0 "$STF"; chmod -R go-w "$STF"
[ "$(sha_of "$STF/Contents/MacOS/RDNA4FB")" = "$NEWF" ] || exit 1
rm -rf "$TF"; mv "$STF" "$TF"; /bin/sync
NEWPL=$(sha_of "$TF/Contents/Info.plist")
/usr/bin/perl -e 'my ($m,$uf,$ob,$nb,$op,$np)=@ARGV; local $/; open my $f,"<",$m or die; my $t=<$f>; close $f;
  my $n=($t =~ s/("com\.hackintosh\.RDNA4FB": \[")[^"]+(", ")[0-9A-Fa-f-]{36}("\])/${1}0.0.34${2}$uf$3/g); die "fb entry $n\n" unless $n==1;
  $n=($t =~ s/$ob/$nb/g); die "fb binary hash $n\n" unless $n==1;
  if ($op ne $np) { $n=($t =~ s/$op/$np/g); die "fb plist hash $n\n" unless $n==1; }
  open my $o,">","$m.tmp" or die; print $o $t; close $o;' "$M" "$NUF" "$OLDF" "$NEWF" "$OLDPL" "$NEWPL"
/usr/bin/perl "$B/r982b/check-manifest.pl" "$M.tmp" "" >/dev/null || exit 1
chown 0:0 "$M.tmp"; chmod 644 "$M.tmp"; mv -f "$M.tmp" "$M"; ok=1
echo "KURULDU: RDNA4FB 0.0.34 ($NUF), liste guncel."
echo "== kmutil:"; /usr/bin/kmutil load -p "$TF" 2>&1 | tail -3 || true
