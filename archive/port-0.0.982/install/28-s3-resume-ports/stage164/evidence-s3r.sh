#!/bin/sh
# S3 resume test, step 2 (run as root, in the boot after arm-s3r.sh): checks that this boot is armed (kernel driver "armed", RDNA4FB and
# Navi48Framebuffer without the sleep veto), waits for the boot guard, asks for a system sleep with a scheduled wake (no button
# needed), records what the driver says after the wake (resume state, display, kernel log, the picture) and restarts the machine by
# itself --restart-after s after the wake (mandatory: the resume is not complete yet).
#   evidence-s3r.sh --sleep-in 30 --wake-in 75 --restart-after 150
set -u
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
S=$HOME/rdna4-build/navi44/stage164
SLEEPIN=30; RESTART=0; WAKEIN=75
while [ $# -gt 0 ]; do
  case "$1" in
    --sleep-in) SLEEPIN=${2:-30}; shift 2;;
    --restart-after) RESTART=${2:-150}; shift 2;;
    --wake-in) WAKEIN=${2:-75}; shift 2;;
    *) echo "bilinmeyen: $1"; exit 1;;
  esac
done
[ "$RESTART" -gt 0 ] 2>/dev/null || { echo "--restart-after <saniye> zorunlu"; exit 1; }
D=$S/runs/$(/bin/date +%Y%m%d-%H%M%S); /bin/mkdir -p "$D" || exit 1
say() { echo "$*"; echo "$(/bin/date '+%H:%M:%S') $*" >> "$D/run.log"; /bin/sync; }
props() { /usr/sbin/ioreg -l -w0 2>/dev/null | /usr/bin/grep -oE '"(Navi48,S3Resume[A-Za-z0-9]*|RDNA4,S3Resume|Navi48,BootRates|Navi48,NativeBoot|Navi48,ColdLight[A-Za-z]*)" = "[^"]*"' > "$1" 2>&1; }
# --- 1. is this boot armed? -----------------------------------------------------------------------------------------------------
props "$D/props-before.txt"
/usr/bin/pmset -g assertions > "$D/assertions-before.txt" 2>&1
/usr/bin/pmset -g > "$D/pmset-before.txt" 2>&1
bad=""
/usr/bin/grep -q '"Navi48,S3ResumeState" = "armed' "$D/props-before.txt" || bad="$bad cekirdek-kurulu-degil"
/usr/bin/grep -q 'RDNA4,S3Resume' "$D/props-before.txt" || bad="$bad RDNA4FB-isareti-yok"
prev=$(/usr/bin/grep 'System sleep preventers' "$D/assertions-before.txt")
echo "$prev" | /usr/bin/grep -qE 'AMDRDNA4FB|Navi48Framebuffer' && bad="$bad uyku-engeli-duruyor"
if [ -n "$bad" ]; then say "DURDUM: bu acilis uyku denemesine hazir degil ($bad ). Hicbir sey degistirmedim. Kayit: $D"; exit 1; fi
say "acilis hazir: $prev"
i=0; while /usr/bin/pgrep -f nbguard.sh >/dev/null 2>&1 && [ $i -lt 200 ]; do [ $i = 0 ] && say "acilis koruyucusu bitmesini bekliyorum (en cok 200 s)"; i=$((i+1)); /bin/sleep 1; done
/usr/bin/touch /private/tmp/n48-log-request; /bin/sleep 4
L=$(/bin/ls -t /Library/Logs/RDNA4/n48-log-*.txt 2>/dev/null | /usr/bin/head -1); [ -n "$L" ] && /bin/cp -p "$L" "$D/n48-log-before.txt"
# --- 2. heartbeat, sleep, wake -------------------------------------------------------------------------------------------------
(/usr/bin/script -q -t 0 "$D/kernel-stream.txt" /usr/bin/log stream --style compact --predicate 'process == "kernel"' </dev/null >/dev/null 2>&1 &)
(while :; do /bin/sync; /bin/sleep 0.5; done) &
say "kayit basladi; $SLEEPIN s sonra uyku, $WAKEIN s sonra zamanli uyanis, uyanistan $RESTART s sonra yeniden baslatma. Dokunmayin."
t0=$(/bin/date +%s); last=$t0; asked=0
while :; do
  now=$(/bin/date +%s)
  [ $((now - t0)) -ge 1200 ] && { say "20 dakika doldu, uyanis gorulmedi"; break; }
  if [ $asked = 0 ] && [ $((now - t0)) -ge "$SLEEPIN" ]; then
    asked=1; say "zamanli uyanis: $WAKEIN s ($(/usr/bin/pmset relative wake "$WAKEIN" 2>&1 | /usr/bin/tr '\n' ' '))"; say "pmset sleepnow"; /usr/bin/pmset sleepnow >> "$D/run.log" 2>&1
  fi
  gap=$((now - last)); echo "$now $(/bin/date '+%H:%M:%S') gap=$gap" >> "$D/heartbeat.txt"
  if [ $gap -ge 8 ]; then
    W=$D/wake1; /bin/mkdir -p "$W"
    say "UYANIS: ${gap} s bosluk. Kayit toplaniyor; $RESTART s sonra yeniden baslatma"
    /usr/sbin/sysctl kern.sleeptime kern.waketime kern.wakereason > "$W/sysctl.txt" 2>&1
    i=0
    while [ $i -lt "$RESTART" ]; do
      /bin/sleep 1; i=$((i+1))
      # 0.1.38: 9 s after the wake was seen (the resume has ended by then) the fresh-session Metal tests start, as the user, in the background
      [ "$i" = 9 ] && { (/bin/launchctl asuser 501 /usr/bin/sudo -u "${SUDO_USER:-$USER}" /bin/sh "$S/suite-after-wake.sh" > "$W/suite.txt" 2>&1 &) ; say "yeni oturum cizim testleri basladi"; }
      case "$i" in 5|15|26|30|43|60|100|140) props "$W/props-$i.txt"; /usr/bin/pmset -g assertions > "$W/assertions-$i.txt" 2>&1
        /usr/bin/touch /private/tmp/n48-log-request;;
      esac
      case "$i" in 10|20|28|35|45|65|105|145) L=$(/bin/ls -t /Library/Logs/RDNA4/n48-log-*.txt 2>/dev/null | /usr/bin/head -1); [ -n "$L" ] && /bin/cp -p "$L" "$W/n48-log-at-$i.txt";; esac
      case "$i" in 20|60|120) ( { echo "== $i s WindowServer $(/usr/bin/pgrep -x WindowServer | /usr/bin/tr '\n' ' ')"; /usr/bin/perl -e 'alarm 5; exec @ARGV' /usr/bin/su <user> -c $HOME/rdna4-build/hdr/tools/modes2 2>&1 | /usr/bin/head -6; } >> "$W/picture.txt" 2>&1 & ) ;; esac
      # 0.1.38b: where does a fresh test process wait? Two user-space samples of the running test, 3 and 13 s after the tests started
      case "$i" in 12|22) ( P=$(/usr/bin/pgrep -x Resolve | /usr/bin/head -1); [ -n "$P" ] && /usr/bin/sample "$P" 1 -file "$W/sample-$i.txt" >/dev/null 2>&1 & ) ;; esac
    done
    /usr/bin/pmset -g log 2>/dev/null | /usr/bin/grep -E 'Sleep|Wake|Failure|Kernel Client Acks' | /usr/bin/tail -40 > "$W/pmset-log.txt"
    /bin/sync; say "yeniden baslatiliyor"; /sbin/shutdown -r now >> "$D/run.log" 2>&1; exit 0
  fi
  last=$now; /bin/sleep 1
done
