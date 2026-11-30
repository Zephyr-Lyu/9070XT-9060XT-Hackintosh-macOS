#!/bin/sh
# Re-installs the applist-sync job (script + launchd plist) from ~/rdna4-build/applist-sync. No restart needed. Run as root.
set -eu
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
B=$HOME/rdna4-build; L=/usr/local/navi48/local; P=/Library/LaunchDaemons/com.navi48.local.applist-sync.plist
/bin/launchctl bootout system/com.navi48.local.applist-sync 2>/dev/null || true
mkdir -p "$L"; cp "$B/applist-sync/applist_sync.py" "$L/applist_sync.py"; chown -R 0:0 "$L"; chmod 755 "$L"; chmod 644 "$L/applist_sync.py"
cp "$B/applist-sync/com.navi48.local.applist-sync.plist" "$P"; chown 0:0 "$P"; chmod 644 "$P"
/bin/launchctl bootstrap system "$P"
/bin/sleep 3
echo "hizmet: $(/bin/launchctl print system/com.navi48.local.applist-sync 2>/dev/null | /usr/bin/grep -E 'runs =' | tr -d '\t'); erken liste: $(/usr/sbin/nvram navi48-applist | cut -f2 | tr ',' '\n' | wc -l | tr -d ' ') anahtar"
