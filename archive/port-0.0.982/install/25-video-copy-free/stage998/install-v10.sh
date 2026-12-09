#!/bin/sh
# Hardware video, 24 Nov 2026: VP9 profile 2 (10-bit, YouTube HDR) decode and hardware video with the second monitor at any refresh
# rate. Kernel 0.0.998 (install-k998.sh: WD EFI + manifest line), Navi48VADriver 0.5.7 (507, signed here), the VP9 capability list with
# profile 2 (/usr/local/navi48/gva/vp9_10.plist + gva-boot.py). Run as root, restart.   Undo: rollback-v10.sh
set -eu
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
B=$HOME/rdna4-build; S=$B/video10/stage; G=/usr/local/navi48/gva; BK=$B/backup/preV10
VA=$B/repo/port-0.0.982/install/17-vadriver-0.5.6
[ "$(/usr/libexec/PlistBuddy -c 'Print :CFBundleVersion' /Library/GPUBundles/Navi48VADriver.bundle/Contents/Info.plist)" = 506 ] || { echo "DURDUM: kurulu video surucusu 506 degil"; exit 1; }
/usr/local/navi48/python/bin/python3 -B -c "import ast; ast.parse(open('$S/gva-boot.py').read())" || { echo "DURDUM: gva-boot.py bozuk"; exit 1; }
/usr/bin/plutil -lint "$S/vp9_10.plist" >/dev/null || { echo "DURDUM: vp9_10.plist bozuk"; exit 1; }
/bin/sh "$S/install-k998.sh"
if ! /bin/sh "$VA/install-vadriver.sh" 507 "$S/Navi48VADriver.bundle" 506 "$BK-va"; then
  echo "HATA: video surucusu kurulamadi; cekirdek de geri aliniyor"; /bin/sh "$S/rollback-k998.sh" || true; exit 1
fi
[ -f "$BK/gva-boot.py" ] || cp -p "$G/gva-boot.py" "$BK/gva-boot.py"
cp "$S/vp9_10.plist" "$G/vp9_10.plist"; cp "$S/gva-boot.py" "$G/gva-boot.py.new"; chown 0:0 "$G/vp9_10.plist" "$G/gva-boot.py.new"; chmod 644 "$G/vp9_10.plist" "$G/gva-boot.py.new"
mv -f "$G/gva-boot.py.new" "$G/gva-boot.py"
echo "KURULDU: cekirdek 0.0.998, Navi48VADriver 507, VP9 10-bit yetenek listesi. Simdi yeniden baslat."
