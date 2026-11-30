#!/bin/sh
# Undo of STAGE E: Metal 140 and its manifest back, the applist-sync job removed ("Steam Helper" stays on the allow-list). Run as root, then restart.
set -eu
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
B=$HOME/rdna4-build
/bin/launchctl bootout system/com.navi48.local.applist-sync 2>/dev/null || true
rm -f /Library/LaunchDaemons/com.navi48.local.applist-sync.plist /usr/local/navi48/local/applist_sync.py
rmdir /usr/local/navi48/local 2>/dev/null || true
sh "$B/r982d/rollback-metal.sh" 140 "$B/backup/preE"
