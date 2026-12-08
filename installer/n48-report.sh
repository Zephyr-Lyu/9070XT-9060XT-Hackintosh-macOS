#!/bin/sh
# n48-report.sh - "RDNA4 Report": a bug-report file on the Desktop, without private data. No password needed.
# Contains: macOS version, the card's PCI ids, versions of the driver's own / required kexts, an ALLOW-LIST of the driver's registry
# properties, the driver's log of this start and of the three before it (saved by the com.navi48.bootlog service), with serial
# numbers, EDID bytes, user / host names and home paths removed.
# rc4l (24 Nov 2026): also why WindowServer did or did not come up on the card: its crash reports of this start, what launchd saw
# of its exits, the Metal driver's (Navi48Metal) own lines inside WindowServer, and the tails of the driver's service logs. One of
# those (navi48-desktop-startup.log) is readable by root only: for it macOS's own password dialog appears once (cancel = left out).
# Prints the path of the file it wrote.
set -u
PATH=/usr/bin:/bin:/usr/sbin:/sbin
out="${N48R_DIR:-$HOME/Desktop}/rdna4-report-$(date +%Y%m%d-%H%M%S)"
mkdir -p "$out"
scrub() {   # remove what could identify the person or the machine
  sed -E -e "s#/Users/[^/ ]+#/Users/<user>#g" -e "s#$(id -un)#<user>#g" -e "s#$(scutil --get LocalHostName 2>/dev/null || echo NOHOST)#<host>#g" \
         -e '/[Ss]erial|IOPlatformUUID|EDID bytes|edid raw|crashReporterKey|sleepWakeUUID|deviceIdentifier|"sessionID"|"userID"/d' -e 's/([0-9A-F]{8}-[0-9A-F]{4}-[0-9A-F]{4}-[0-9A-F]{4}-[0-9A-F]{12})/<uuid>/g'
}
{ sw_vers; uname -m; } > "$out/macos.txt"
# every AMD device (vendor 1002), one block each: the registry lists a device's properties in alphabetical order, so the
# vendor is known only after the device id was seen: collect the block first, print it when it is an AMD one
ioreg -r -c IOPCIDevice -d 1 -l 2>/dev/null | awk '/^\+-o / { if (keep) printf "%s", blk; blk = $0 "\n"; keep = 0; next }
  /"vendor-id" = <02100000>/ { keep = 1 }
  /"(vendor-id|device-id|revision-id|subsystem-id|subsystem-vendor-id|class-code)" = / { blk = blk $0 "\n" }
  END { if (keep) printf "%s", blk }' > "$out/card.txt"
kmutil showloaded --list-only 2>/dev/null | grep -E "navi48|RDNA4FB|Lilu|AMFIAnchor|localanchor|accelprobe" | awk '{print $6, $7}' > "$out/kexts.txt"
# rc4n: the signing trust. WindowServer loads the Metal bundle only when the anchor in the EFI (Navi48LocalAnchor, read by
# AMFIAnchor) carries the SAME root as the bundle's signature; otherwise "mapping process is a platform binary, but mapped file is
# not" and WindowServer aborts ("Failed to create MetalDevice"), seen on a tester's machine 24 Nov 2026.
{ echo "anchors loaded (AMFIAnchorProvider):"
  ioreg -r -c AMFIAnchorProvider -l -d1 2>/dev/null | grep -o '"AMFIAnchorProviderID" = "[^"]*"' | sed 's/^/  /'
  for b in Navi48Metal Navi48VADriver; do
    echo "$b.bundle signed by:"; codesign -dvvv "/Library/GPUBundles/$b.bundle" 2>&1 | grep -E '^Authority=' | sed 's/^/  /'
  done
  a=$(ioreg -r -c AMFIAnchorProvider -l -d1 2>/dev/null | grep -o 'com\.navi48\.localanchor\.[0-9a-f]*' | sed 's/.*\.//' | sort -u)
  r=$(codesign -dvvv /Library/GPUBundles/Navi48Metal.bundle 2>&1 | sed -n 's/^Authority=Navi48 Local Root CA //p')
  if [ -z "$a" ]; then echo "VERDICT: no Navi48 anchor is loaded (the booted EFI has no Navi48LocalAnchor.kext, or AMFIAnchor did not take it)"
  elif [ -z "$r" ]; then echo "VERDICT: the Metal bundle is not signed by this Mac's chain"
  elif printf '%s\n' $a | grep -qx "$r"; then echo "VERDICT: match ($r)"
  else echo "VERDICT: MISMATCH: anchor(s) $a, bundle root $r (the EFI's anchor belongs to another signing chain)"; fi
  echo "installer receipt EFI: $(awk -F'\t' '$1=="efi" {print $2}' "/Library/Application Support/RDNA4/receipt.txt" 2>/dev/null)"
  echo "EFI partitions on this Mac: $(diskutil list 2>/dev/null | grep -c ' EFI ')"
} 2>&1 | scrub > "$out/trust.txt"
ioreg -r -c Navi48Bringup -l 2>/dev/null | grep -E '"(Navi48,(CardProfile|GcLayout|FanPolicy|FanSettings|NativeBoot|VCN50|VCNService|VCNServiceLastReply|VCNRuntime|VCNRuntimeHistory[0-9]+|GvaState|GfxClockPolicy|GfxClockGating|GfxClockMinimum|IdleX|BusyBoost|MainDisplay|UnprovenStageCap|Stage[A-Za-z]*|LadderSkipped|SecondSlot|VcnPowerHintAtStart|UserQ|PcieLinkAtStart)|IP,[A-Z]+|VRAM,TotalMB|PSP,Stage)"' | scrub > "$out/driver.txt"
boot=$(sysctl -n kern.boottime | sed -E 's/^[^0-9]*sec = ([0-9]+).*/\1/')
/usr/bin/log show --style compact --start "$(date -r "$boot" '+%Y-%m-%d %H:%M:%S')" --predicate 'eventMessage CONTAINS "Navi48Bringup:" OR eventMessage CONTAINS "RDNA4FB:"' 2>/dev/null | tail -4000 | scrub > "$out/kernel-log.txt"
# the driver's OWN log (macOS stores none of Navi48Bringup's lines; the com.navi48.bootlog service saves them as root):
# ask for a fresh copy of this start, wait for it, then take this start and the three before it
req=/private/tmp/n48-log-request; : > "$req" 2>/dev/null
i=0; while [ -e "$req" ] && [ "$i" -lt 8 ]; do sleep 1; i=$((i + 1)); done
mkdir -p "$out/driver-log"
ls -t /Library/Logs/RDNA4/n48-log-*.txt 2>/dev/null | head -4 | while IFS= read -r f; do scrub < "$f" > "$out/driver-log/$(basename "$f")"; done
[ -n "$(ls "$out/driver-log" 2>/dev/null)" ] || echo "no saved driver log (the com.navi48.bootlog service has not run: restart once after installing)" > "$out/driver-log/none.txt"
{ for k in navi48-n44 navi48-nativeboot navi48-gfxmax navi48-gfxcg navi48-idlex navi48-gfxmin navi48-fan-zero navi48-boost navi48-gva navi48-vcnrt navi48-vcnhint; do printf "%s=%s\n" "$k" "$(nvram "$k" 2>/dev/null | cut -f2-)"; done
  # rc4p: the boot guard's record and flags (which switches it arms again after a verified boot), and whether AMFI is weakened by a boot-arg
  echo "guard record: $(head -1 /usr/local/navi48/nb/state 2>/dev/null)"
  echo "guard flags: $(ls /usr/local/navi48/nb 2>/dev/null | grep '^always' | tr '\n' ' ')"
  ba=$(nvram boot-args 2>/dev/null | cut -f2-)
  echo "boot-args amfi: $(printf '%s' "$ba" | tr ' ' '\n' | grep -i -E '^(amfi|amfi_get_out_of_my_way|-amfipassbeta)' | tr '\n' ' ')"
  echo "csr-active-config: $(nvram csr-active-config 2>/dev/null | cut -f2-)"
  # rc5e: the whole boot-args line (driver switches and OpenCore options, nothing personal): shows a switch that never reached the kernel
  echo "boot-args: $ba"
} > "$out/switches.txt"
tail -60 /var/log/navi48-nbguard.log 2>/dev/null | scrub > "$out/boot-guard.txt"
# rc4k: when did each part of this start come up? (RDNA4FB is in the auxiliary kext collection, which macOS loads from user space)
{ echo "kernel start:   $(date -r "$boot" '+%Y-%m-%d %H:%M:%S')"
  echo "launchd:        $(ps -o lstart= -p 1 2>/dev/null)"
  for p in kernelmanagerd WindowServer loginwindow; do echo "$p: $(ps -axo lstart=,comm= 2>/dev/null | grep "/$p\$" | head -1)"; done
  echo "now:            $(date '+%Y-%m-%d %H:%M:%S')"
} > "$out/timing.txt" 2>&1
/usr/bin/log show --style compact --start "$(date -r "$boot" '+%Y-%m-%d %H:%M:%S')" --predicate 'process == "kernelmanagerd"' 2>/dev/null | head -120 | scrub > "$out/kernelmanagerd.txt"
ls /Library/GPUBundles 2>/dev/null > "$out/gpubundles.txt"
# rc7l: Safari's GPU path (nb/gpubundle-links.sh): the links, whether the second name is the real folder's own code, the switch
{ sd=/System/Library/CoreServices/CoreTypes.bundle/Contents/Library/RDNA4
  echo "switch: $([ -f /usr/local/navi48/nb/no-safari-gpu ] && echo 'switched off (nb/no-safari-gpu)' || echo on)"
  echo "authenticated root: $(csrutil authenticated-root status 2>/dev/null | sed 's/.*: *//')"
  for b in Navi48Metal Navi48VADriver; do
    g=/Library/GPUBundles/$b.bundle; r=/Library/GPUBundles/.$b.bundle.real
    if [ -L "$g" ]; then t=$(readlink "$g"); else t="(real folder, no link)"; fi
    hr=$(codesign -d --verbose=3 "$r" 2>&1 | sed -n 's/^CDHash=//p'); ht=$(codesign -d --verbose=3 "$g" 2>&1 | sed -n 's/^CDHash=//p')
    same=no; [ -n "$hr" ] && [ "$hr" = "$ht" ] && same=yes
    echo "$b: -> $t; same code as the real folder: $same"
  done
  echo "Safari's GPU processes now: $(pgrep -f com.apple.WebKit.GPU.xpc | tr '\n' ' ')"
  for p in $(pgrep -f com.apple.WebKit.GPU.xpc | head -3); do
    echo "  $p maps: $(vmmap "$p" 2>/dev/null | grep -E 'Navi48Metal$|Navi48VADriver$|AppleH264SW|AppleHEVCSW' | awk '{print $NF}' | sort -u | tr '\n' ' ')"
  done
  echo "last link lines of the boot guard:"; grep -E "link: " /var/log/navi48-nbguard.log 2>/dev/null | tail -6
} > "$out/safari.txt" 2>&1
printf "navi48-n44=%s\n" "$(nvram navi48-n44 2>/dev/null | cut -f2-)" > "$out/test-step.txt"
# a step that stopped the previous boot: its kernel lines (if they reached the disk) and the newest panic of the last day
/usr/bin/log show --style compact --last 6h --predicate 'eventMessage CONTAINS "Navi48Bringup: card:" OR eventMessage CONTAINS "Navi48Bringup: stages:" OR eventMessage CONTAINS "Navi48Bringup: psp"' 2>/dev/null | tail -800 | scrub > "$out/earlier-boots.txt"
# rc7o-test: the sleep / wake lines of this AND the previous boots (a failed wake ends in a forced restart: its lines are only here)
/usr/bin/log show --style compact --last 12h --predicate 'eventMessage CONTAINS "s3resume" OR eventMessage CONTAINS "coldlight" OR eventMessage CONTAINS "main rates" OR eventMessage CONTAINS "bootcap" OR eventMessage CONTAINS "RDNA4FB: power" OR eventMessage CONTAINS "Navi48Bringup: dmub"' 2>/dev/null | tail -3000 | scrub > "$out/sleep-wake.txt"
ioreg -r -c Navi48Bringup -l 2>/dev/null | grep -E '"Navi48,(S3|MainRates)' | cut -c1-400 | scrub > "$out/sleep-state.txt"
p=$(find /Library/Logs/DiagnosticReports -name "*.panic" -mtime -1 2>/dev/null | sort | tail -1); [ -n "$p" ] && scrub < "$p" > "$out/last-panic.txt"
# ---- rc4l: WindowServer on the card (a tester's 19 Nov boot: native boot ACTIVE, then WindowServer restarted in a loop and the
# driver disarmed the display path; the report could not show why) ----
since=$(date -r "$boot" '+%Y-%m-%d %H:%M:%S')
ws="$out/windowserver"; mkdir -p "$ws"
# 1. its crash reports since this start, newest 6 (admins can read them: group _analyticsusers)
n=0
ls -t /Library/Logs/DiagnosticReports/WindowServer*.ips /Library/Logs/DiagnosticReports/Retired/WindowServer*.ips 2>/dev/null | while IFS= read -r f; do
  [ "$n" -lt 6 ] || break
  [ "$(stat -f %m "$f" 2>/dev/null || echo 0)" -ge "$boot" ] || continue
  n=$((n + 1))
  if [ -r "$f" ]; then scrub < "$f" > "$ws/$(basename "$f").txt"; else echo "$(basename "$f"): not readable for this user" >> "$ws/crash-reports-unreadable.txt"; fi
done
ls "$ws" 2>/dev/null | grep -q '\.ips' || [ -e "$ws/crash-reports-unreadable.txt" ] || echo "no WindowServer crash report since this start" > "$ws/no-crash-report.txt"
# 2. what launchd saw of WindowServer in this start (every exit, signal and new start)
/usr/bin/log show --style compact --start "$since" --predicate 'process == "launchd" AND eventMessage CONTAINS "WindowServer"' 2>/dev/null \
  | grep -iE 'exit|crash|signal|spawn|launch|failed|service inactive|removing' | head -300 | scrub > "$ws/launchd.txt"
# 3. the Metal driver's own lines inside WindowServer (Navi48Metal, its Vulkan driver), from the start: the first 3000 and the last 1000
/usr/bin/log show --style compact --start "$since" --predicate 'process == "WindowServer" AND (sender == "Navi48Metal" OR eventMessage CONTAINS[c] "navi48" OR eventMessage CONTAINS[c] "radv" OR eventMessage CONTAINS[c] "vulkan")' 2>/dev/null > "$ws/.metal.tmp"
{ head -3000 "$ws/.metal.tmp"; l=$(wc -l < "$ws/.metal.tmp"); [ "$l" -gt 4000 ] && { echo "... ($((l - 4000)) lines left out) ..."; tail -1000 "$ws/.metal.tmp"; } || tail -n +3001 "$ws/.metal.tmp"; } | scrub > "$ws/metal-driver.txt"
# 3b. the scan-out lines of the whole start, never cut by the 4000-line limit above (which display was acquired, taken back for a size change or switched off, and when): the last 1500
grep -E 'scanout \(instance|TAKEN BACK|FAIL CLOSED|instance geometry|scanout ACQUIRED|display surface #|m6: surfaces' "$ws/.metal.tmp" 2>/dev/null | tail -1500 | scrub > "$ws/metal-scanout.txt"
rm -f "$ws/.metal.tmp"
# 4. WindowServer's own errors and faults of this start (the first 1500)
/usr/bin/log show --style compact --start "$since" --predicate 'process == "WindowServer" AND (messageType == error OR messageType == fault)' 2>/dev/null | head -1500 | scrub > "$ws/errors.txt"
# 5. the driver's service logs (last 400 lines each); the ones only root may read are read through macOS's password dialog, once
sv="$out/services"; mkdir -p "$sv"; need=""
for f in /var/log/navi48-desktop-startup.log /var/log/navi48-desktop-watch.log /var/log/navi48-apps.log /var/log/navi48-nbguard.log /var/log/navi48-gva.log; do
  [ -e "$f" ] || { echo "$(basename "$f"): absent" >> "$sv/absent.txt"; continue; }
  if [ -r "$f" ]; then tail -n 400 "$f" | scrub > "$sv/$(basename "$f" .log).txt"; else need="$need $f"; fi
done
# rc4q: the same password dialog also runs the READ-ONLY probe (/usr/local/navi48/n48probe: GPU temperature, fan speed, the display
# clock registers the video engine samples; register reads through the driver, nothing is written or sent to the firmware).
PROBE=${N48R_PROBE:-/usr/local/navi48/n48probe}
if [ -n "$need" ] || [ -x "$PROBE" ]; then
  if [ "${N48R_NOADMIN:-0}" = 1 ]; then echo "root-only, not read (N48R_NOADMIN=1):$need" > "$sv/root-only-not-read.txt"
  else
    osascript -e "do shell script \"for f in$need; do echo \\\"==== \$f\\\"; /usr/bin/tail -n 400 \$f; done; echo '==== n48probe'; if [ -x $PROBE ]; then $PROBE 2>&1; else echo 'no probe installed'; fi; /usr/bin/true\" without altering line endings with administrator privileges with prompt \"RDNA4 Report wants to read the RDNA4 driver's own service log and the card's temperature and clock registers (read-only, nothing else).\"" > "$sv/.root.tmp" 2>/dev/null \
      && { awk '/^==== n48probe$/ {p=1; next} !p' "$sv/.root.tmp" | scrub > "$sv/root-only-logs.txt"; awk '/^==== n48probe$/ {p=1; next} p' "$sv/.root.tmp" > "$out/probe.txt"; } \
      || echo "root-only, not read (the password dialog was cancelled):$need" > "$sv/root-only-not-read.txt"
    rm -f "$sv/.root.tmp"
  fi
fi
( cd "$(dirname "$out")" && zip -qr "$(basename "$out").zip" "$(basename "$out")" ) && rm -rf "$out"
echo "$out.zip"
