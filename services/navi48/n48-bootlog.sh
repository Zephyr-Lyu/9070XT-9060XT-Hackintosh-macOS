#!/bin/sh
# n48-bootlog.sh - keeps the driver's own log on disk, so nobody has to type a command to get it.
# Navi48Bringup is loaded by OpenCore; macOS stores none of its messages. The driver keeps them in memory and only answers
# an administrator. launchd runs this script as root (com.navi48.bootlog):
#   - at every start: the log is saved at once (the whole start-up of the driver is in it by then), then again while the
#     desktop comes up (20 s, 60 s, 120 s, 200 s), to /Library/Logs/RDNA4/n48-log-<start time>.txt;
#   - whenever /private/tmp/n48-log-request appears (RDNA4 Report creates it): saved again, so a report is up to date.
# The logs of the last 8 starts are kept. Read-only for the driver and the card.
PATH=/usr/bin:/bin:/usr/sbin:/sbin
D=/Library/Logs/RDNA4
PY=/usr/local/navi48/python/bin/python3
TOOL=/usr/local/navi48/n48-log.py
REQ=/private/tmp/n48-log-request
mkdir -p "$D" && chmod 755 "$D"
boot=$(sysctl -n kern.boottime | sed -E 's/^[^0-9]*sec = ([0-9]+).*/\1/')
f="$D/n48-log-$(date -r "$boot" '+%Y%m%d-%H%M%S').txt"
save() {
  "$PY" -I -B "$TOOL" "$f.new" >/dev/null 2>&1 || { rm -f "$f.new"; return 1; }
  chmod 644 "$f.new"; mv -f "$f.new" "$f"
}
save
rm -f "$REQ"
[ -e "$D/.start-$boot" ] && exit 0          # a request later in the same start: saved above, done
rm -f "$D"/.start-*; : > "$D/.start-$boot"
ls -t "$D"/n48-log-*.txt 2>/dev/null | tail -n +9 | while IFS= read -r old; do rm -f "$old"; done
i=0
while [ "$i" -lt 200 ]; do                  # the first minutes of this start: later lines, and requests made meanwhile
  sleep 1; i=$((i + 1))
  # only a plain file is a request: a folder put there by any user could not be removed by rm -f and made this loop save the log every second
  if [ -f "$REQ" ] && [ ! -L "$REQ" ]; then save; rm -f "$REQ"; continue; fi
  case "$i" in 20|60|120|200) save ;; esac
done
exit 0
