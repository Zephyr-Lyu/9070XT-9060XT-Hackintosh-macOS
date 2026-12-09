#!/bin/sh
# HDR stage 2 (24 Nov 2026): kernel Navi48Bringup 0.0.994 (WD EFI) = 0.0.993 + the HDR static metadata SDP on the main DisplayPort stream
# (dcn41/dcn41_dp_hdr.c, src/dcn/navi48_dp_hdr.inc, the DP-want tick; off before every rate transition), and RDNA4FB 0.0.28
# (/Library/Extensions) = 0.0.27 + the private HDR answer (Navi48DpHdr.h; the packet from the monitor's EDID). NVRAM rdna4-hdr=63
# (argument; 31 = stage 1 only, no signal). Run as root, the user Allows RDNA4FB, restart.   Undo: rollback-hdr2.sh
set -eu
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
SW=${1:-63}
case "$SW" in ''|*[!0-9]*) echo "DURDUM: anahtar sayi olmali"; exit 1;; esac
B=$HOME/rdna4-build; S=$B/hdr/stage2; BK=$B/backup/preHDR2; M=/usr/local/navi48/desktop/manifest.json; X=/Library/Extensions
NK=$S/Navi48Bringup.kext; NF=$S/RDNA4FB.kext
die() { echo "DURDUM: $*"; exit 1; }
sha_of() { /usr/bin/shasum -a 256 "$1" | cut -d' ' -f1; }
uuid_of() { /usr/bin/otool -l "$1" | /usr/bin/awk '/LC_UUID/ {f=1} f && /uuid/ {print toupper($2); exit}'; }
OLDK=e4cb459781c022ae2dee20f6360809d8bfdf4119a97dd18380d9b2eeb2b04f3a
NEWK=af00b1f37d1f9eeff5113b0ecefab5bc4d157aa3f5360dad92f13556e0f119e2
OLDF=72e446ebdc5bc6471c1771a123e306dc631eb06cbb4dd4bb62b4633625d19142
NEWF=90225f46a0a43c5b5bfa7f17c4ac01a4db1062c97081d77e09c50d979000a1bf
[ "$(sha_of "$NK/Contents/MacOS/Navi48Bringup")" = "$NEWK" ] || die "yeni cekirdek derlenen degil"
[ "$(sha_of "$NF/Contents/MacOS/RDNA4FB")" = "$NEWF" ] || die "yeni RDNA4FB derlenen degil"
[ "$(/usr/libexec/PlistBuddy -c 'Print :CFBundleVersion' "$NK/Contents/Info.plist")" = 0.0.994 ] || die "cekirdek 0.0.994 degil"
[ "$(/usr/libexec/PlistBuddy -c 'Print :CFBundleVersion' "$NF/Contents/Info.plist")" = 0.0.28 ] || die "RDNA4FB 0.0.28 degil"
for k in "$NK" "$NF"; do /usr/bin/codesign --verify --strict "$k" || die "muhur: $k"; done
NUK=$(uuid_of "$NK/Contents/MacOS/Navi48Bringup"); NUF=$(uuid_of "$NF/Contents/MacOS/RDNA4FB"); [ ${#NUK} = 36 ] && [ ${#NUF} = 36 ] || die "UUID okunamadi"
/usr/bin/perl "$B/r982b/check-manifest.pl" "$M" "" >/dev/null || die "su anki liste dosyalarla uyusmuyor"
U=<YOUR-EFI-PARTITION-UUID>
dev=$(/usr/sbin/diskutil info "$U" | /usr/bin/awk '/Device Identifier/{print $3}'); /usr/sbin/diskutil mount "$dev" >/dev/null 2>&1 || true
E=$(/usr/sbin/diskutil info "$dev" | /usr/bin/sed -n 's/^ *Mount Point: *//p'); [ -n "$E" ] || die "WD EFI yok"
T="$E/EFI/OC/Kexts/Navi48Bringup.kext"; TF=$X/RDNA4FB.kext
[ "$(sha_of "$T/Contents/MacOS/Navi48Bringup")" = "$OLDK" ] || die "EFI'deki cekirdek 0.0.993 degil, hicbir sey degistirmedim"
[ "$(sha_of "$TF/Contents/MacOS/RDNA4FB")" = "$OLDF" ] || die "kurulu RDNA4FB 0.0.27 degil, hicbir sey degistirmedim"
free=$(/bin/df -k "$E" | /usr/bin/awk 'NR == 2 {print $4}'); [ "${free:-0}" -ge 25000 ] || die "EFI'de yer az"
OLDPL=$(sha_of "$TF/Contents/Info.plist")
if [ ! -d "$BK" ]; then mkdir -p "$BK"; cp -R "$T" "$BK/Navi48Bringup.kext"; cp -Rp "$TF" "$BK/RDNA4FB.kext"; cp -p "$M" "$BK/manifest.json"; /usr/sbin/nvram rdna4-hdr 2>/dev/null | cut -f2 > "$BK/rdna4-hdr" || true; fi
[ "$(sha_of "$BK/Navi48Bringup.kext/Contents/MacOS/Navi48Bringup")" = "$OLDK" ] && [ "$(sha_of "$BK/RDNA4FB.kext/Contents/MacOS/RDNA4FB")" = "$OLDF" ] || die "yedek kurulu surucularle ayni degil"
restore() { rm -rf "$T"; cp -R "$BK/Navi48Bringup.kext" "$T"; rm -rf "$TF"; cp -Rp "$BK/RDNA4FB.kext" "$TF"; cp -p "$BK/manifest.json" "$M"; rm -f "$M.tmp"; /bin/sync; }
ok=0; trap '[ "$ok" = 1 ] || { restore; echo "HATA: eski cekirdek (0.0.993), eski RDNA4FB (0.0.27) ve eski liste geri kondu"; }' EXIT
STG="$E/EFI/OC/Navi48Bringup-994.staging"; rm -rf "$STG"; cp -R "$NK" "$STG"; /bin/sync
[ "$(sha_of "$STG/Contents/MacOS/Navi48Bringup")" = "$NEWK" ] && /usr/bin/cmp -s "$STG/Contents/Info.plist" "$NK/Contents/Info.plist" || exit 1
rm -rf "$T"; mv "$STG" "$T"; /bin/sync
STF=$X/.RDNA4FB-028.staging; rm -rf "$STF"; cp -R "$NF" "$STF"; chown -R 0:0 "$STF"; chmod -R go-w "$STF"
[ "$(sha_of "$STF/Contents/MacOS/RDNA4FB")" = "$NEWF" ] || exit 1
rm -rf "$TF"; mv "$STF" "$TF"; /bin/sync
NEWPL=$(sha_of "$TF/Contents/Info.plist")
/usr/bin/perl -e 'my ($m,$uk,$uf,$ob,$nb,$op,$np)=@ARGV; local $/; open my $f,"<",$m or die; my $t=<$f>; close $f;
  my $n=($t =~ s/("com\.navi48\.bringup": \[")[^"]+(", ")[0-9A-Fa-f-]{36}("\])/${1}0.0.994${2}$uk$3/g); die "bringup entry $n\n" unless $n==1;
  $n=($t =~ s/("com\.hackintosh\.RDNA4FB": \[")[^"]+(", ")[0-9A-Fa-f-]{36}("\])/${1}0.0.28${2}$uf$3/g); die "fb entry $n\n" unless $n==1;
  $n=($t =~ s/$ob/$nb/g); die "fb binary hash $n\n" unless $n==1; $n=($t =~ s/$op/$np/g); die "fb plist hash $n\n" unless $n==1;
  open my $o,">","$m.tmp" or die; print $o $t; close $o;' "$M" "$NUK" "$NUF" "$OLDF" "$NEWF" "$OLDPL" "$NEWPL"
/usr/bin/perl "$B/r982b/check-manifest.pl" "$M.tmp" "" >/dev/null || exit 1
chown 0:0 "$M.tmp"; chmod 644 "$M.tmp"; mv -f "$M.tmp" "$M"; ok=1
/usr/sbin/nvram rdna4-hdr="$SW"
echo "KURULDU: cekirdek 0.0.994 ($NUK) EFI'de, RDNA4FB 0.0.28 ($NUF), liste guncel, rdna4-hdr=$(/usr/sbin/nvram rdna4-hdr | cut -f2). Yedek: $BK"
echo "== kmutil:"; /usr/bin/kmutil load -p "$TF" 2>&1 | tail -3 || true
