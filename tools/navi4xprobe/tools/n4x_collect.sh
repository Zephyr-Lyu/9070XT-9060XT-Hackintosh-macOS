#!/bin/sh
# Collects what Navi4xProbe found on THIS boot into one archive to send back. No sudo needed.
# It saves ONLY: the probe's registry node, the probe's kernel log lines, the macOS version and the
# names/versions of loaded third-party kexts. No serial numbers, no user names, no other logs.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
out="$PWD/n4x-report-$(date +%Y%m%d-%H%M%S)"
mkdir -p "$out"
if ! /usr/sbin/ioreg -r -c Navi4xProbe -l -a > "$out/probe.plist" 2>/dev/null || ! /usr/bin/grep -q N4X "$out/probe.plist"; then
  echo "Navi4xProbe is not running on this boot."
  echo "Check: the kext is in EFI/OC/Kexts and enabled in config.plist, and boot-args contain n4xprobe=1."
  rm -rf "$out"; exit 1
fi
boot=$(/usr/sbin/sysctl -n kern.boottime | /usr/bin/sed -E 's/.*sec = ([0-9]+).*/\1/')
/usr/bin/log show --style compact --info --start "$(/bin/date -r "$boot" '+%Y-%m-%d %H:%M:%S')" \
  --predicate 'eventMessage CONTAINS "Navi4xProbe:"' > "$out/kernel-log.txt" 2>&1 || true
/usr/bin/sw_vers > "$out/macos.txt"
/usr/bin/kmutil showloaded --list-only 2>/dev/null | /usr/bin/grep -v com.apple | /usr/bin/awk '{print $6, $7}' > "$out/third-party-kexts.txt" || true
/usr/bin/python3 -I "$here/n4x_report.py" "$out/probe.plist" > "$out/report.txt" 2>&1 || true
/usr/bin/tar -czf "$out.tar.gz" -C "$(dirname "$out")" "$(basename "$out")"
cat "$out/report.txt" | head -40
echo
echo "Saved: $out.tar.gz  (please send this file back)"
