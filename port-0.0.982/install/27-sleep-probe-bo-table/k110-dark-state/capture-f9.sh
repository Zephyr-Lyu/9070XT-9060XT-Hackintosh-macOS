#!/bin/sh
# Log capture around an f->9 / 9->f attempt. NO root, changes nothing in the system (it only asks the driver's log service for a
# fresh log file, as HANDOVER.md describes). Start it in Terminal BEFORE the sleep attempt; it samples every 5 s for 15 minutes and
# syncs after every round, so the files survive a reset. Output: wrongstack/sleep/dark/runs/<time>/
set -u
D=$HOME/rdna4-build/wrongstack/sleep/dark/runs/$(/bin/date +%Y%m%d-%H%M%S); /bin/mkdir -p "$D" || exit 1
{ /bin/date; /usr/sbin/kextstat 2>/dev/null | /usr/bin/grep -iE "navi48|rdna4" | /usr/bin/awk '{print $6, $7}'; /usr/sbin/sysctl -n kern.bootargs; } > "$D/start.txt" 2>&1
echo "kayit: $D (15 dakika; Ctrl-C ile durur)"
i=0
while [ "$i" -lt 180 ]; do
  i=$((i + 1)); now=$(/bin/date +%H:%M:%S)
  # 1) registry: rate state, main display, scan format, video window events
  { echo "== $now"; /usr/sbin/ioreg -l -w0 2>/dev/null | /usr/bin/grep -oE '"Navi48,(BootRates|MainDisplay|ScanFmt|DpWant|DpConnector|VCNRuntime)[A-Za-z0-9]*" = [^,}]*' | /usr/bin/cut -c1-400; } >> "$D/ioreg.txt"
  # 2) the driver's own log: ask for a fresh file, keep the newest copy, pull the lines that matter
  /usr/bin/touch /private/tmp/n48-log-request 2>/dev/null
  L=$(/bin/ls -t /Library/Logs/RDNA4/n48-log-*.txt 2>/dev/null | /usr/bin/head -1)
  if [ -n "$L" ]; then
    /bin/cp -p "$L" "$D/driver-log.txt" 2>/dev/null
    /usr/bin/grep -nE "power-changed=|power-invalidated|power-notifier|DP memory refused|capabilities-current=|WATCHDOG restoring|clock hold|DP pair diag" "$D/driver-log.txt" > "$D/driver-hits.txt" 2>/dev/null
  fi
  # 3) power management: the dark-state transitions
  /usr/bin/pmset -g log 2>/dev/null | /usr/bin/grep -E "f->9|9->f|Idle Sleep|Software Sleep|Entering Sleep|DarkWake|Wake from|Requesting full wake" | /usr/bin/tail -30 > "$D/pmset.txt"
  /bin/sync
  /bin/sleep 5
done
/usr/bin/log show --last 20m --predicate 'sender == "Navi48Bringup" OR eventMessage CONTAINS "PMRD" OR eventMessage CONTAINS "capabilit"' 2>/dev/null | /usr/bin/tail -400 > "$D/unified.txt"
/bin/sync; echo "bitti: $D"
