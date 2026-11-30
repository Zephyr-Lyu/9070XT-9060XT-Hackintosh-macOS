#!/bin/sh
# S3 step 1: the evidence run, INSIDE the identify-only + witness boot (after arm-evidence.sh + restart). Run as root (it writes NVRAM).
#   sudo sh evidence-run.sh              checks, restores the boot switches, then records; YOU start the sleep (Apple menu > Sleep)
#   sudo sh evidence-run.sh --sleep-in 30   the same, and asks macOS to sleep after 30 s (pmset sleepnow) - for a blind / ssh run
# Without --restart-after it never restarts or shuts down the machine. With --restart-after N it restarts cleanly N s after the first
# recorded wake (the screen is black then; a clean restart instead of a reset also commits NVRAM). It refuses to go on (and never sleeps the machine) when this is not a probe boot.
# Output: wrongstack/sleep/s3/step1/runs/<time>/ ; every line is synced to disk, so a reset after a bad wake loses nothing.
set -u
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
S=$HOME/rdna4-build/navi44/stage115; SNAP=$S/nvram-before-probe.txt
SLEEPIN=0; RESTART=0; WAKEIN=0
while [ $# -gt 0 ]; do
  case "$1" in
    --sleep-in) SLEEPIN=${2:-30}; shift 2 2>/dev/null || shift;;
    --restart-after) RESTART=${2:-20}; shift 2 2>/dev/null || shift;;
    --wake-in) WAKEIN=${2:-75}; shift 2 2>/dev/null || shift;;      # 0.1.15 kit: a scheduled wake N s after the sleep request, so nobody has to press a button      # 0.1.14 kit: a clean restart N s after the first recorded wake
    *) echo "bilinmeyen: $1"; exit 1;;
  esac
done
case "$SLEEPIN$RESTART$WAKEIN" in ""|*[!0-9]*) echo "--sleep-in <saniye> --restart-after <saniye>"; exit 1;; esac
D=$S/runs/$(/bin/date +%Y%m%d-%H%M%S); /bin/mkdir -p "$D" || exit 1
say() { echo "$*"; echo "$(/bin/date '+%H:%M:%S') $*" >> "$D/run.log"; /bin/sync; }
# --- 1. is this really the probe boot? ---------------------------------------------------------------------------------------
IO=$(/usr/sbin/ioreg -l -w0 2>/dev/null)
echo "$IO" | /usr/bin/grep -oE '"(Navi48,S3Probe|RDNA4,S3Probe|Navi48,S3Witness)" = "[^"]*"' > "$D/probe-props.txt"
echo "$IO" | /usr/bin/grep -oE '\+-o (Navi48Bringup|AMDRDNA4FB|Navi48Framebuffer|IONDRVFramebuffer|Navi48Accelerator)  <class [A-Za-z0-9_]+' | /usr/bin/sort | /usr/bin/uniq -c > "$D/gpu-services.txt"
/usr/bin/pmset -g assertions > "$D/assertions-before.txt" 2>&1
/usr/bin/pmset -g > "$D/pmset-before.txt" 2>&1
{ /bin/date; /usr/sbin/sysctl -n kern.bootargs; /usr/sbin/kextstat 2>/dev/null | /usr/bin/awk '{print $6, $7}' | /usr/bin/grep -viE '^com\.apple'; /usr/sbin/nvram navi48-s3probe 2>&1; } > "$D/start.txt" 2>&1
/usr/sbin/ioreg -p IOUSB -w0 > "$D/usb-before.txt" 2>&1
/sbin/ifconfig -a 2>/dev/null | /usr/bin/grep -E '^[a-z0-9]+:|status:|inet ' > "$D/net-before.txt"
# what an earlier attempt left in NVRAM (e.g. one that ended in a reset), kept before this run overwrites it
/usr/sbin/nvram navi48-s3log > "$D/nvram-s3log-before.txt" 2>&1
ev() { /usr/sbin/ioreg -r -c N48S3Witness -d1 -w0 2>/dev/null | /usr/bin/grep -oE '"Navi48,S3(Evidence[A-Za-z]*|Card|VramTest)" = ("[^"]*"|[0-9]+)' | /usr/bin/sed -e 's/; #/\
#/g' > "$1.new" && /bin/mv -f "$1.new" "$1"; }
/bin/sync
bad=""
/usr/bin/grep -q 'Navi48,S3Probe' "$D/probe-props.txt" || bad="$bad cekirdek-isareti-yok"
/usr/bin/grep -q 'RDNA4,S3Probe' "$D/probe-props.txt" || bad="$bad RDNA4FB-isareti-yok"
/usr/bin/grep -q 'Navi48,S3Witness" = "armed: power node registered, priority client registered' "$D/probe-props.txt" || bad="$bad kaydedici-kurulu-degil"
/usr/bin/grep -q 'Navi48Bringup  <class' "$D/gpu-services.txt" && bad="$bad cekirdek-surucusu-BAGLI"
prev=$(/usr/bin/grep 'System sleep preventers' "$D/assertions-before.txt")
echo "$prev" | /usr/bin/grep -qE 'AMDRDNA4FB|Navi48Framebuffer' && bad="$bad uyku-engeli-duruyor"
if [ -n "$bad" ]; then
  say "DURDUM: bu bir identify-only acilis degil ($bad ). Hicbir sey degistirmedim, uyku baslatmadim. Kayit: $D"
  exit 1
fi
say "identify-only acilis dogrulandi. $prev"
echo "$prev" | /usr/bin/grep -qE 'preventers: *[^ ]' && say "UYARI: baska bir surucu sistem uykusunu engelliyor (yukaridaki satir): makine yine f->9'da kalabilir; sonuc bunu gosterir"
# --- 2. put the boot switches back (the guard clears them in a boot where the driver shows no state) ---------------------------
i=0; while /usr/bin/pgrep -f nbguard.sh >/dev/null 2>&1 && [ $i -lt 200 ]; do [ $i = 0 ] && say "acilis koruyucusu (nbguard) hala calisiyor, bitmesini bekliyorum (en cok 200 s)"; i=$((i+1)); /bin/sleep 1; done
if /usr/bin/pgrep -f nbguard.sh >/dev/null 2>&1; then
  say "UYARI: nbguard bitmedi; anahtarlari geri YAZMADIM (sonraki acilista koruyucu kendisi kurar ve bir kez yeniden baslatir)"
elif [ -s "$SNAP" ]; then
  n=0
  for k in navi48-nativeboot navi48-bootrates navi48-dp2boot navi48-gfxcg navi48-surfalign navi48-gfxmax navi48-idlex navi48-nouserq navi48-gfxmin navi48-fclkmin navi48-noaspm navi48-mmoff navi48-vcnhint navi48-applist; do
    want=$(/usr/bin/awk -F'\t' -v k="$k" '$1 == k {print $2; exit}' "$SNAP")
    [ -n "$want" ] || continue
    now=$(/usr/sbin/nvram "$k" 2>/dev/null | /usr/bin/awk -F'\t' '{print $2}')
    [ "$now" = "$want" ] && continue
    /usr/sbin/nvram "$k=$want" 2>/dev/null && n=$((n+1))
  done
  /usr/sbin/nvram -s 2>/dev/null; /bin/sync
  say "acilis anahtarlari kayittan geri yazildi ($n degisiklik): sonraki acilis normal acilis"
else
  say "UYARI: $SNAP yok; anahtarlari geri yazamadim (sonraki acilista koruyucu kendisi kurar ve bir kez yeniden baslatir)"
fi
/usr/sbin/nvram -p | /usr/bin/grep -E '^navi48-' | /usr/bin/cut -c1-120 > "$D/nvram-after-restore.txt"; /bin/sync
# --- 3. heartbeat: one line per second; a gap = the machine was asleep (or frozen) ---------------------------------------------
say "kayit basladi. $([ "$SLEEPIN" -gt 0 ] && echo "$SLEEPIN s sonra uyku istenecek." || echo "Simdi Elma menusu > Uyku.") Uyandirmak icin klavye / fare / guc dugmesi. 20 dakika sonra kendiliginden biter."
# 114b (26 Nov 2026): the first run stopped 21 s after the wake and the system log lost its last 6 s. The kernel's live log goes to
# disk unbuffered (script -t 0 = a pty, flushed on every write) and a second loop syncs twice a second, so the last lines survive.
(/usr/bin/script -q -t 0 "$D/kernel-stream.txt" /usr/bin/log stream --style compact --predicate 'process == "kernel"' </dev/null >/dev/null 2>&1 &)
(/usr/bin/script -q -t 0 "$D/user-stream.txt" /usr/bin/log stream --style compact --predicate 'process == "WindowServer" OR process == "powerd" OR process == "bluetoothd" OR process == "airportd" OR process == "loginwindow" OR process == "watchdogd"' </dev/null >/dev/null 2>&1 &)
(while :; do /bin/sync; /bin/sleep 0.5; done) &
t0=$(/bin/date +%s); last=$t0; woke=0; asked=0
while :; do
  now=$(/bin/date +%s)
  [ $((now - t0)) -ge 1200 ] && break
  if [ "$SLEEPIN" -gt 0 ] && [ $asked = 0 ] && [ $((now - t0)) -ge "$SLEEPIN" ]; then asked=1; [ "$WAKEIN" -gt 0 ] && { say "zamanli uyanis: $WAKEIN s ($(/usr/bin/pmset relative wake "$WAKEIN" 2>&1 | /usr/bin/tr '\n' ' '))"; /usr/bin/pmset -g sched >> "$D/run.log" 2>&1; }; say "pmset sleepnow"; /usr/bin/pmset sleepnow >> "$D/run.log" 2>&1; fi
  gap=$((now - last))
  ev "$D/evidence-live.txt"      # the witness's list, on disk once a second: the last copy before the sleep survives a bad wake
  echo "$now $(/bin/date '+%H:%M:%S') gap=$gap" >> "$D/heartbeat.txt"; /bin/sync
  if [ $gap -ge 8 ]; then
    woke=$((woke + 1)); W=$D/wake$woke; /bin/mkdir -p "$W"
    say "UYANIS $woke: ${gap} s bosluk (uyku ya da donma). Durum toplaniyor..."
    /bin/cp -p "$D/evidence-live.txt" "$W/evidence-last-before.txt" 2>/dev/null      # written before the gap
    ev "$W/evidence.txt"; /usr/sbin/nvram navi48-s3log > "$W/nvram-s3log.txt" 2>&1; /bin/sync
    /usr/sbin/sysctl kern.sleeptime kern.waketime kern.wakereason > "$W/sysctl.txt" 2>&1
    /usr/bin/pmset -g log 2>/dev/null | /usr/bin/grep -E 'Software Sleep|Idle Sleep|Entering Sleep|Wake from|DarkWake|f->9|9->f|Failure|Kernel Client Acks|Sleep  |Wake  ' | /usr/bin/tail -40 > "$W/pmset-log.txt"
    /usr/bin/pmset -g assertions > "$W/assertions.txt" 2>&1
    /usr/sbin/ioreg -p IOUSB -w0 > "$W/usb.txt" 2>&1
    /usr/bin/diff "$D/usb-before.txt" "$W/usb.txt" > "$W/usb-diff.txt" 2>&1 && echo "USB agaci ayni" > "$W/usb-diff.txt"
    /sbin/ifconfig -a 2>/dev/null | /usr/bin/grep -E '^[a-z0-9]+:|status:|inet ' > "$W/net.txt"
    /usr/bin/diff "$D/net-before.txt" "$W/net.txt" > "$W/net-diff.txt" 2>&1 && echo "ag arayuzleri ayni" > "$W/net-diff.txt"
    /usr/sbin/ioreg -l -w0 2>/dev/null | /usr/bin/grep -oE '"(IOPCIPMCSState|Wake Type|IOPMSystemSleepType)" = [^,}]*' | /usr/bin/sort | /usr/bin/uniq -c > "$W/ioreg-power.txt"
    /usr/sbin/kextstat 2>/dev/null | /usr/bin/awk '{print $6, $7}' | /usr/bin/grep -iE 'WCN7850|Bluetooth|USBToolBox|RTL812|navi48|RDNA4' > "$W/kexts.txt"
    /usr/bin/log show --last 3m --predicate 'eventMessage CONTAINS "PMRD" OR eventMessage CONTAINS "ACPI" OR sender == "RDNA4FB" OR eventMessage CONTAINS "s3-witness"' 2>/dev/null | /usr/bin/tail -300 > "$W/unified.txt"
    /bin/sync
    say "UYANIS $woke kaydedildi: $W (sleeptime/waketime: $(/usr/bin/tr '\n' ' ' < "$W/sysctl.txt" | /usr/bin/cut -c1-200))"
    /usr/bin/say "wake recorded" 2>/dev/null &
    if [ "$RESTART" -gt 0 ]; then
      say "$RESTART s sonra temiz yeniden baslatma (--restart-after)"
      i=0; while [ $i -lt "$RESTART" ]; do /bin/sleep 1; i=$((i+1)); ev "$W/evidence-late.txt"; echo "$(/bin/date +%s) $(/bin/date '+%H:%M:%S') after-wake load=$(/usr/sbin/sysctl -n vm.loadavg)" >> "$D/heartbeat.txt"; /bin/sync
        [ $((i % 10)) = 5 ] && { /usr/bin/pmset -g assertions > "$W/assertions-$i.txt" 2>&1; /bin/ps -axo pid,stat,pcpu,etime,comm -r 2>/dev/null | /usr/bin/head -15 > "$W/ps-$i.txt"; }
      done
      /usr/sbin/nvram navi48-s3log > "$W/nvram-s3log-late.txt" 2>&1; /usr/sbin/nvram -s 2>/dev/null; /bin/sync
      say "yeniden baslatiliyor"; /sbin/shutdown -r now >> "$D/run.log" 2>&1; exit 0
    fi
    now=$(/bin/date +%s)
  fi
  last=$now
  /bin/sleep 1
done
say "bitti: $D (uyanis sayisi: $woke)"
