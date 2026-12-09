#!/bin/sh
# STAGE E (20 Nov 2026):
#   Navi48Metal 141      -[MTLDevice dedicatedMemorySize] = the card's size, so OpenGL reports 16304 MB of video memory instead of 1024
#                        (Feral's Rise of the Tomb Raider refuses a card below 1500 MB)
#   applist-sync         /usr/local/navi48/local/applist_sync.py + /Library/LaunchDaemons/com.navi48.local.applist-sync.plist:
#                        the early application allow-list (NVRAM navi48-applist) follows the allow-list service at once
#   "Steam Helper"       on the allow-list (Steam keeps its helper where the automatic discovery does not look)
# Run as root, then RESTART AT ONCE.
set -eu
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
B=$HOME/rdna4-build
sh "$B/r982d/install-metal.sh" 141 "$B/metal-build/in141/Navi48Metal.bundle" 140 "$B/backup/preE"
L=/usr/local/navi48/local; P=/Library/LaunchDaemons/com.navi48.local.applist-sync.plist
mkdir -p "$L"; cp "$B/applist-sync/applist_sync.py" "$L/applist_sync.py"; chown -R 0:0 "$L"; chmod 755 "$L"; chmod 644 "$L/applist_sync.py"
cp "$B/applist-sync/com.navi48.local.applist-sync.plist" "$P"; chown 0:0 "$P"; chmod 644 "$P"
/bin/launchctl bootout system/com.navi48.local.applist-sync 2>/dev/null || true
/bin/launchctl bootstrap system "$P"
/usr/local/navi48/python/bin/python3 -I -B /usr/local/navi48/apps/apps2.py --allow "Steam Helper" >/dev/null 2>&1 || echo "UYARI: Steam Helper eklenemedi"
/bin/sleep 2
/usr/local/navi48/python/bin/python3 -I -B "$L/applist_sync.py" || true
echo "erken liste: $(/usr/sbin/nvram navi48-applist | cut -f2 | tr ',' '\n' | wc -l | tr -d ' ') anahtar; hizmet: $(/bin/launchctl print system/com.navi48.local.applist-sync 2>/dev/null | /usr/bin/grep -c 'state = ')"
echo "KURULDU: Metal 141 + applist-sync. Simdi hemen yeniden baslat."
