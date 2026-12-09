#!/bin/sh
# STAGE F (20 Nov 2026): Navi48Metal 142 (an IOSurface texture with an sRGB twin format gets a format-mutable image, so a view that differs
# only in sRGB-ness works: Rise of the Tomb Raider draws into its BGRA8Unorm_sRGB drawable through a BGRA8Unorm view) and "Steam Helper"
# taken OFF the allow-list again (with the GPU Steam's own interface drew a skewed cyan band over its Play row; without it it renders in
# software, as before). Run as root, then RESTART AT ONCE.
set -eu
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
B=$HOME/rdna4-build
sh "$B/r982d/install-metal.sh" 142 "$B/metal-build/in142/Navi48Metal.bundle" 141 "$B/backup/preF"
/usr/local/navi48/python/bin/python3 -I -B /usr/local/navi48/apps/apps2.py --deny "Steam Helper" >/dev/null 2>&1 || echo "UYARI: Steam Helper listeden cikarilamadi"
/bin/sleep 2; /usr/local/navi48/python/bin/python3 -I -B /usr/local/navi48/local/applist_sync.py || true
echo "izin listesinde Steam Helper: $(/usr/bin/grep -c '^Steam Helper$' /usr/local/navi48/apps/allow.txt); haric listesinde: $(/usr/bin/grep -c '^Steam Helper$' /usr/local/navi48/apps/exclude.txt)"
echo "KURULDU: Metal 142. Simdi hemen yeniden baslat."
