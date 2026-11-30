#!/bin/sh
# RDNA4FB 0.0.31 (24 Nov 2026): HDR without a boot-arg / NVRAM variable (an absent rdna4-hdr = 127 built in). Installs the kext in /L/E with
# its manifest lines, then deletes the NVRAM variable rdna4-hdr (saved in the backup). Run as root, Allow RDNA4FB in Privacy & Security,
# restart.   Undo: rollback-fb31.sh
set -eu
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
B=$HOME/rdna4-build; S=$B/hdr/stage3d; BK=$B/backup/preFB31; M=/usr/local/navi48/desktop/manifest.json; X=/Library/Extensions
NF=$S/RDNA4FB.kext; TF=$X/RDNA4FB.kext
die() { echo "DURDUM: $*"; exit 1; }
sha_of() { /usr/bin/shasum -a 256 "$1" | cut -d' ' -f1; }
uuid_of() { /usr/bin/otool -l "$1" | /usr/bin/awk '/LC_UUID/ {f=1} f && /uuid/ {print toupper($2); exit}'; }
OLDF=46bccdc3643b981c6a190a5030f6e90f92191f5b7d3d19bb366bb7255d2ecd3f
NEWF=ad6213f7a4e61c4ce88c894acb8f9434e43a67d9f1a7a75d6eeebd2d1ac3b9cf
[ "$(sha_of "$NF/Contents/MacOS/RDNA4FB")" = "$NEWF" ] || die "yeni RDNA4FB derlenen degil"
[ "$(/usr/libexec/PlistBuddy -c 'Print :CFBundleVersion' "$NF/Contents/Info.plist")" = 0.0.31 ] || die "RDNA4FB 0.0.31 degil"
/usr/bin/codesign --verify --strict "$NF" || die "muhur: $NF"
NUF=$(uuid_of "$NF/Contents/MacOS/RDNA4FB"); [ ${#NUF} = 36 ] || die "UUID okunamadi"
/usr/bin/perl "$B/r982b/check-manifest.pl" "$M" "" >/dev/null || die "su anki liste dosyalarla uyusmuyor"
[ "$(sha_of "$TF/Contents/MacOS/RDNA4FB")" = "$OLDF" ] || die "kurulu RDNA4FB 0.0.30 degil, hicbir sey degistirmedim"
OLDPL=$(sha_of "$TF/Contents/Info.plist")
if [ ! -d "$BK" ]; then mkdir -p "$BK"; cp -Rp "$TF" "$BK/RDNA4FB.kext"; cp -p "$M" "$BK/manifest.json"; /usr/sbin/nvram rdna4-hdr 2>/dev/null | cut -f2 > "$BK/rdna4-hdr" || true; fi
[ "$(sha_of "$BK/RDNA4FB.kext/Contents/MacOS/RDNA4FB")" = "$OLDF" ] || die "yedek kurulu surucuyle ayni degil"
restore() { rm -rf "$TF"; cp -Rp "$BK/RDNA4FB.kext" "$TF"; cp -p "$BK/manifest.json" "$M"; rm -f "$M.tmp"; /bin/sync; }
ok=0; trap '[ "$ok" = 1 ] || { restore; echo "HATA: eski RDNA4FB (0.0.30) ve eski liste geri kondu; NVRAM degismedi"; }' EXIT
STF=$X/.RDNA4FB-031.staging; rm -rf "$STF"; cp -R "$NF" "$STF"; chown -R 0:0 "$STF"; chmod -R go-w "$STF"
[ "$(sha_of "$STF/Contents/MacOS/RDNA4FB")" = "$NEWF" ] || exit 1
rm -rf "$TF"; mv "$STF" "$TF"; /bin/sync
NEWPL=$(sha_of "$TF/Contents/Info.plist")
/usr/bin/perl -e 'my ($m,$uf,$ob,$nb,$op,$np)=@ARGV; local $/; open my $f,"<",$m or die; my $t=<$f>; close $f;
  my $n=($t =~ s/("com\.hackintosh\.RDNA4FB": \[")[^"]+(", ")[0-9A-Fa-f-]{36}("\])/${1}0.0.31${2}$uf$3/g); die "fb entry $n\n" unless $n==1;
  $n=($t =~ s/$ob/$nb/g); die "fb binary hash $n\n" unless $n==1; $n=($t =~ s/$op/$np/g); die "fb plist hash $n\n" unless $n==1;
  open my $o,">","$m.tmp" or die; print $o $t; close $o;' "$M" "$NUF" "$OLDF" "$NEWF" "$OLDPL" "$NEWPL"
/usr/bin/perl "$B/r982b/check-manifest.pl" "$M.tmp" "" >/dev/null || exit 1
chown 0:0 "$M.tmp"; chmod 644 "$M.tmp"; mv -f "$M.tmp" "$M"; ok=1
/usr/sbin/nvram -d rdna4-hdr 2>/dev/null || true
echo "KURULDU: RDNA4FB 0.0.31 ($NUF), liste guncel, NVRAM rdna4-hdr silindi (eski deger: $(cat "$BK/rdna4-hdr" 2>/dev/null)). Yedek: $BK"
echo "== kmutil:"; /usr/bin/kmutil load -p "$TF" 2>&1 | tail -3 || true
