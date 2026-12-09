#!/bin/sh
# Ports step 3a (28 Nov 2026): kernel 0.1.66 (WD EFI; = 0.1.65 + the HDMI monitor on PHY C as second display, ONLY with NVRAM navi48-hdmic=1)
# + RDNA4FB 0.0.42 (/Library/Extensions; = 0.0.41 + generated HiDPI sizes only on panels >= 3840 wide). On this 9070 XT nothing changes.
# Expects 0.1.65 / 0.0.41 installed. Backup: backup/pre166. Undo: rollback-166.sh. Run as root; then Allow if macOS asks, and restart.
# kexts in System Settings > Privacy & Security if macOS asks, and restart.
set -eu
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
B=$HOME/rdna4-build; S=$B/navi44/stage166; BK=$B/backup/pre166; M=/usr/local/navi48/desktop/manifest.json
die() { echo "DURDUM: $*"; exit 1; }
sha_of() { /usr/bin/shasum -a 256 "$1" | cut -d' ' -f1; }
uuid_of() { /usr/bin/otool -l "$1" | /usr/bin/awk '/LC_UUID/ {f=1} f && /uuid/ {print toupper($2); exit}'; }
OLDK=498a064d14ce4ca1f15295c8e4e1d960263416a12cb58bfe74a5de76dc7a61a9; NEWK=a08491d52a35410d5556d54e05cea3953a225fd64d00916eeeeb0291bab812e4
OLDF=975af1b44bcd45cb923d042de7739cdaa4165fe9b2de028e865e69ba910b20f8; NEWF=70a9b315a2e8af7de4e80e3aa779a3a548a73639389a1b863df5895fddf1d468
NK=$S/Navi48Bringup.kext; NF=$S/RDNA4FB.kext
TF=/Library/Extensions/RDNA4FB.kext
[ "$(sha_of "$NK/Contents/MacOS/Navi48Bringup")" = "$NEWK" ] || die "yeni cekirdek derlenen degil"
[ "$(sha_of "$NF/Contents/MacOS/RDNA4FB")" = "$NEWF" ] || die "yeni RDNA4FB derlenen degil"
for k in "$NK" "$NF"; do /usr/bin/codesign --verify --strict "$k" || die "muhur: $k"; done
NUK=$(uuid_of "$NK/Contents/MacOS/Navi48Bringup"); NUF=$(uuid_of "$NF/Contents/MacOS/RDNA4FB")
[ ${#NUK} = 36 ] && [ ${#NUF} = 36 ] || die "UUID okunamadi"
/usr/bin/perl "$B/r982b/check-manifest.pl" "$M" "" >/dev/null || die "su anki liste dosyalarla uyusmuyor"
[ "$(sha_of "$TF/Contents/MacOS/RDNA4FB")" = "$OLDF" ] || die "kurulu RDNA4FB 0.0.41 degil, hicbir sey degistirmedim"
U=<YOUR-EFI-PARTITION-UUID>
dev=$(/usr/sbin/diskutil info "$U" | /usr/bin/awk '/Device Identifier/{print $3}'); /usr/sbin/diskutil mount "$dev" >/dev/null 2>&1 || true
E=$(/usr/sbin/diskutil info "$dev" | /usr/bin/sed -n 's/^ *Mount Point: *//p'); [ -n "$E" ] || die "WD EFI yok"
T="$E/EFI/OC/Kexts/Navi48Bringup.kext"
[ "$(sha_of "$T/Contents/MacOS/Navi48Bringup")" = "$OLDK" ] || die "EFI'deki cekirdek 0.1.65 degil, hicbir sey degistirmedim"
free=$(/bin/df -k "$E" | /usr/bin/awk 'NR == 2 {print $4}'); [ "${free:-0}" -ge 25000 ] || die "EFI'de yer az"
OLDPF=$(sha_of "$TF/Contents/Info.plist")
rm -rf "$BK"; mkdir -p "$BK"; cp -R "$T" "$BK/Navi48Bringup.kext"; cp -Rp "$TF" "$BK/RDNA4FB.kext"; cp -p "$M" "$BK/manifest.json"; /bin/sync
restore() { /bin/rm -rf "$T" "$TF"; cp -R "$BK/Navi48Bringup.kext" "$T"; cp -Rp "$BK/RDNA4FB.kext" "$TF"; cp -p "$BK/manifest.json" "$M"; /bin/rm -f "$M.tmp"; /bin/sync; }
ok=0; trap '[ "$ok" = 1 ] || { restore; echo "HATA: eski iki surucu ve eski liste geri kondu"; }' EXIT
STG="$E/EFI/OC/Navi48Bringup-166.staging"; /bin/rm -rf "$STG"; cp -R "$NK" "$STG"; /bin/sync
[ "$(sha_of "$STG/Contents/MacOS/Navi48Bringup")" = "$NEWK" ] || exit 1
/bin/rm -rf "$T"; mv "$STG" "$T"
for p in "$NF:$TF"; do src=${p%%:*}; dst=${p##*:}; stg="$dst.s166"; rm -rf "$stg"; cp -R "$src" "$stg"; chown -R 0:0 "$stg"; chmod -R go-w "$stg"; rm -rf "$dst"; mv "$stg" "$dst"; done
/bin/sync
NEWPF=$(sha_of "$TF/Contents/Info.plist")
/usr/bin/perl -e 'my ($m,$uk,$uf,@h)=@ARGV; local $/; open my $f,"<",$m or die; my $t=<$f>; close $f;
  my $n=($t =~ s/("com\.navi48\.bringup": \[")[^"]+(", ")[0-9A-Fa-f-]{36}("\])/${1}0.1.66${2}$uk$3/g); die "bringup $n\n" unless $n==1;
  $n=($t =~ s/("com\.hackintosh\.RDNA4FB": \[")[^"]+(", ")[0-9A-Fa-f-]{36}("\])/${1}0.0.42${2}$uf$3/g); die "fb $n\n" unless $n==1;
  while (@h) { my ($o,$nw)=splice(@h,0,2); next if $o eq $nw; my $c=($t =~ s/$o/$nw/g); die "hash $o $c\n" unless $c>=1; }
  open my $o,">","$m.tmp" or die; print $o $t; close $o;' "$M" "$NUK" "$NUF" "$OLDF" "$NEWF" "$OLDPF" "$NEWPF"
/usr/bin/perl "$B/r982b/check-manifest.pl" "$M.tmp" "" >/dev/null || exit 1
chown 0:0 "$M.tmp"; chmod 644 "$M.tmp"; mv -f "$M.tmp" "$M"; ok=1
echo "KURULDU: cekirdek 0.1.66 ($NUK) EFI'de; RDNA4FB 0.0.42; liste guncel. Yedek: $BK"
echo "== kmutil:"; /usr/bin/kmutil load -p "$TF" 2>&1 | tail -2 || true
