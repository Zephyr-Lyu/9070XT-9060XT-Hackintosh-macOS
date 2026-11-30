#!/bin/bash
# 0.0.993 = kernel (early app list 128 keys) + nb/applist.py that writes up to what the driver reads. Run as root, then restart. Undo: rollback-993.sh
set -eu
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
B=$HOME/rdna4-build; BK=$B/backup/pre993
# NVRAM must take a ~1.4 KB value (87 keys): checked with a throw-away variable first
t=$(/usr/bin/python3 -c 'print(",".join("%x" % (0x100000000000000 + i) for i in range(90)))')
/usr/sbin/nvram navi48-applisttest="$t" 2>/dev/null || { echo "DURDUM: NVRAM 1.4 KB degeri almadi"; exit 1; }
[ "$(/usr/sbin/nvram navi48-applisttest | cut -f2-)" = "$t" ] || { /usr/sbin/nvram -d navi48-applisttest; echo "DURDUM: NVRAM degeri geri okunamadi"; exit 1; }
/usr/sbin/nvram -d navi48-applisttest; echo "NVRAM ${#t} karakter: ok"
mkdir -p "$BK"; [ -f "$BK/applist.py" ] || cp -p /usr/local/navi48/nb/applist.py "$BK/applist.py"; [ -f "$BK/applist_sync.py" ] || cp -p /usr/local/navi48/local/applist_sync.py "$BK/applist_sync.py"
/bin/sh "$B/r993/install-993-kernel.sh" || exit 1
/usr/bin/cmp -s /usr/local/navi48/nb/applist.py "$B/svc993/applist.py.orig" || /usr/bin/cmp -s /usr/local/navi48/nb/applist.py "$B/svc993/applist.py" || { echo "DURDUM: applist.py beklenen surum degil"; exit 1; }
install -o 0 -g 0 -m 644 "$B/svc993/applist.py" /usr/local/navi48/nb/applist.py
/usr/bin/cmp -s /usr/local/navi48/local/applist_sync.py "$B/svc993/applist_sync.py.orig" || /usr/bin/cmp -s /usr/local/navi48/local/applist_sync.py "$B/svc993/applist_sync.py" || { echo "DURDUM: applist_sync.py beklenen surum degil"; exit 1; }
install -o 0 -g 0 -m 644 "$B/svc993/applist_sync.py" /usr/local/navi48/local/applist_sync.py
echo "KURULDU: cekirdek 0.0.993 + applist.py + applist_sync.py. Simdi yeniden baslat."
