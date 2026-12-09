#!/bin/sh
# The application allow-list service (apps2.py, com.navi48.apps) switches itself off when a boot "went down before the desktop was
# confirmed" (20 Nov 2026 18:49, after the boot in which WindowServer crashed): it writes apps-state/disabled.json and from then on
# every boot logs {"status": "disabled"}; applications that are not already on the early NVRAM list are declined by the driver
# (seen with IriunWebcam: "APP probe: declined ... not allow-listed"). The release build re-enables it only at "the next install".
# This removes the marker, optionally allows the names given as arguments, and starts the service again so the list is applied now.
#   apps-reenable.sh [NAME ...]          Run as root. No restart needed.
set -eu
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
S="/Library/Application Support/Navi48/apps-state"
PY=/usr/local/navi48/python/bin/python3
[ -f "$S/installed.json" ] || { echo "DURDUM: apps2 kurulu degil"; exit 1; }
if [ -f "$S/disabled.json" ]; then
  echo "kapatma nedeni: $(/usr/bin/head -c 300 "$S/disabled.json")"
  mkdir -p $HOME/rdna4-build/backup/apps-state-disabled
  cp -p "$S/disabled.json" $HOME/rdna4-build/backup/apps-state-disabled/ 2>/dev/null || true
  [ -f "$S/last-revert.json" ] && cp -p "$S/last-revert.json" $HOME/rdna4-build/backup/apps-state-disabled/ 2>/dev/null || true
  rm -f "/Library/Application Support/Navi48/apps-state/disabled.json" "/Library/Application Support/Navi48/apps-state/last-revert.json"
  echo "isaret kaldirildi"
else
  echo "hizmet zaten acik (disabled.json yok)"
fi
for n in "$@"; do
  $PY -I -B /usr/local/navi48/apps/apps2.py --allow "$n" 2>&1 | /usr/bin/tail -1 | /usr/bin/cut -c1-200
done
/bin/launchctl kickstart -k system/com.navi48.apps 2>&1 || true
sleep 8
/usr/bin/tail -2 /var/log/navi48-apps.log | /usr/bin/cut -c1-160
