#!/bin/sh
# roadmap-4k160 N1: the native boot's safety switch. NVRAM navi48-nativeboot=1 makes Navi48Bringup activate the displays inside its own
# start(). The driver latches the switch on its first read, BEFORE it publishes "pending" (0.0.845+).
#  1. As soon as the driver shows any state (at most 90 s after this daemon starts) the switch is written to 0. A boot that hangs,
#     panics or goes black is therefore followed by a boot without the native activation after a plain restart.
#  2. 850: with /usr/local/navi48/nb/always present the switch is written back to 1 ONLY after this boot proved good: the kernel says
#     "active" AND the desktop service wrote its success receipt for THIS boot (native presentation verified). So the native boot is the
#     permanent default while it keeps working, and switches itself off the first time it does not.
#  3. 878 (after 12 Nov 2026: a freeze AFTER a verified boot left the switch at 0, and the boots without the native activation were
#     garbage with two DisplayPort displays): the guard keeps its OWN record on disk, $NB/state:
#        attempted   a native boot was seen starting (written at once; a boot that hangs in it leaves this behind)
#        verified    that native boot was verified (rule 2)
#        failed      it stopped, or was not verified
#        healed      the switches were re-armed from this record (once; only a verified boot makes it "verified" again)
#     and Navi48Bringup 0.0.878 decides more states by itself, with nothing changed:
#        "failed:foreign-main"   the display the firmware lit is not the one the driver is qualified on (cabling). No native boot was
#                                tried: the switches are put back as they were, and re-armed when the record says "verified".
#     879: Navi48Bringup now boots a foreign display natively (its firmware mode, no rate engines) - an EXPERIMENTAL path that only
#     exists in that cabling. Whatever it ends in ("active", "failed:foreign-<step>", a missing receipt), it never counts against the
#     qualified layout: with "Navi48,MainDisplay" = "foreign: ..." the record and the switches are handled exactly like the refusal.
#        "failed:needs-native"   the switch was 0 with two DisplayPort displays, or "off": re-armed ONLY when the record says "verified"
#                                (= the last native boot was good, so the 0 is a lost write, not a failure). The record becomes "healed".
# On this machine a DELETED variable comes back after a restart; a written one persists. So "off" is the value 0, never a delete.
LOG=${N48G_LOG:-/var/log/navi48-nbguard.log}
NB=${N48G_DIR:-/usr/local/navi48/nb}
NVRAM=${N48G_NVRAM:-/usr/sbin/nvram}
IOREG=${N48G_IOREG:-/usr/sbin/ioreg}
SYSCTL=${N48G_SYSCTL:-/usr/sbin/sysctl}
SLEEP=${N48G_SLEEP:-/bin/sleep}
R=${N48G_RECEIPT:-/Library/Application Support/Navi48/desktop-startup-state/receipt.json}
W1=${N48G_WAIT1:-90}; W2=${N48G_WAIT2:-240}
now() { /bin/date '+%Y-%m-%d %H:%M:%S'; }
val() { v=$(echo "$1" | /usr/bin/awk '{print $NF}'); case "$v" in 1) echo 1;; *) echo 0;; esac; }
# 889 (after 12 Nov 2026 21:07): on this machine an NVRAM write reaches the firmware's storage only at a clean shutdown or when a sync is
# forced. The write-back of a verified boot was therefore LOST by every later reset or panic (the clear at boot + 1 s had been carried to
# storage by the system's own early sync), and the boot after a reset came up without the native activation: a broken login screen with
# no input, which the user can only reset again. So every write of this guard is now forced to storage ("nvram -s"), and
RESTART=${N48G_RESTART:-/sbin/shutdown -r now}
nsync() { $NVRAM -s 2>/dev/null; /bin/sync; }
APPLIST=${N48G_APPLIST:-/usr/local/navi48/python/bin/python3 -I -B $NB/applist.py}      # 895
# rc5h: Safari's links to the system copies of the Metal bundle and the video driver (installer's optional system-video step): made
# or taken back first, at every start, before anything waits (nb/gpubundle-links.sh; silent while all is in order, one log line per change)
[ -f "$NB/gpubundle-links.sh" ] && N48G_DIR="$NB" N48G_LOG="$LOG" /bin/sh "$NB/gpubundle-links.sh" >/dev/null 2>&1
arm() {      # the switches to 1, each only while its flag file exists (the layout is decided by what is connected at each boot)
  $NVRAM navi48-nativeboot=1 2>/dev/null
  [ -f "$NB/always-rates" ] && $NVRAM navi48-bootrates=1 2>/dev/null
  [ -f "$NB/always-dp2" ] && $NVRAM navi48-dp2boot=1 2>/dev/null
  [ -f "$NB/always-gfxcg" ] && $NVRAM navi48-gfxcg=1 2>/dev/null      # 887: GFX clock gating stays on only while this flag file exists
  [ -f "$NB/always-surfalign" ] && $NVRAM navi48-surfalign=1 2>/dev/null   # 890: the 256-byte IOSurface row alignment, the same rule
  [ -f "$NB/always-gfxmax" ] && $NVRAM navi48-gfxmax=1 2>/dev/null         # 891: the GFX clock follows the load (no 200 MHz maximum), the same rule
  nsync
}
# 902: the idle FIX (NVRAM navi48-idlex = 168: first GC flush after the core setup + KMD_QUEUE + the idle poke; 13 Nov 2026: 61 W / 878 MHz
# instead of 130 W / 3350 MHz at the desktop) is still one boot per arming, but a verified boot arms it again while the file
# nb/always-idlex exists. The file holds the value (1..1023, never bit 4 = 16, never bit 6 = 64). A boot that FAILS with it is followed by
# a clean one (897), and after two such failures in a row the file is set aside (nb/always-idlex.off): no endless alternation.
ixperm() {
  [ -f "$NB/always-idlex" ] || return 0
  pv=$(/usr/bin/head -1 "$NB/always-idlex" 2>/dev/null | /usr/bin/tr -d ' \t\r\n')
  case "$pv" in ""|0*|*[!0-9]*|?????*) return 0;; esac
  [ "$pv" -le 1023 ] && [ $(( pv & 16 )) -eq 0 ] && [ $(( pv & 64 )) -eq 0 ] && echo "$pv"
  return 0
}
ixstrike() {      # a failed boot that ran with the PERMANENT value ($1 = what the boot ran with); a one-off experiment value is no strike
  [ -f "$NB/always-idlex" ] || return 0
  [ "$1" = "$(ixperm)" ] || return 0
  sn=$(/usr/bin/head -1 "$NB/idlex-strikes" 2>/dev/null | /usr/bin/tr -cd '0-9'); sn=$(( ${sn:-0} + 1 ))
  echo "$sn" > "$NB/idlex-strikes"
  if [ "$sn" -ge 2 ]; then
    /bin/mv -f "$NB/always-idlex" "$NB/always-idlex.off"; /bin/rm -f "$NB/idlex-strikes"
    echo "$(now) guard: the idle fix failed $sn boots in a row: nb/always-idlex set aside (always-idlex.off); it is not armed again" >> "$LOG"
  else
    echo "$(now) guard: the idle fix failed this boot (strike $sn of 2)" >> "$LOG"
  fi
}
# rc5g: the CARD switches (clock, clock gating, idle fix, surface alignment, VCN hint, ...), written back after a boot whose desktop
# was verified by the success receipt. Shared by the qualified native boot and, since rc5g, by a foreign main display's native boot:
# these switches are about the GPU, not the monitor, and without them a card on a 1440p monitor stayed at the 200 MHz boot maximum
# for good (Geekbench Metal 52k instead of ~150k on an XFX RX 9070 XT, 1 Dec 2026).
card_switches() {
  # 887: GFX clock gating, the same rule (only after a verified boot, only while its flag file exists)
  if [ -f "$NB/always-gfxcg" ]; then
    $NVRAM navi48-gfxcg=1 2>/dev/null; nsync
    echo "$(now) guard: GFX clock gating switch written back to 1" >> "$LOG"
  fi
  # 890: the IOSurface row alignment, the same rule
  if [ -f "$NB/always-surfalign" ]; then
    $NVRAM navi48-surfalign=1 2>/dev/null; nsync
    echo "$(now) guard: IOSurface row alignment switch written back to 1" >> "$LOG"
  fi
  # 891: the GFX clock switch, the same rule
  if [ -f "$NB/always-gfxmax" ]; then
    $NVRAM navi48-gfxmax=1 2>/dev/null; nsync
    echo "$(now) guard: GFX clock switch written back to 1" >> "$LOG"
  fi
  # 895: the early application allow-list, the same rule: the keys of the list the service applied last (nb/applist.py)
  if [ -f "$NB/always-applist" ]; then
    al=$($APPLIST 2>/dev/null | /usr/bin/head -1)
    case "$al" in
      ""|*[!0-9a-f,]*) echo "$(now) guard: early application allow-list NOT written (no usable list from the service yet)" >> "$LOG";;
      *) $NVRAM navi48-applist="$al" 2>/dev/null; nsync
         echo "$(now) guard: early application allow-list written for the next boot (${#al} characters)" >> "$LOG";;
    esac
  fi
  # 908: the media power-down, the same rule
  if [ -f "$NB/always-mmoff" ]; then
    $NVRAM navi48-mmoff=1 2>/dev/null; nsync
    echo "$(now) guard: media power-down switch written back to 1" >> "$LOG"
  fi
  # 906: the GFX soft minimum, the same rule (the file holds MHz; only a usable value is written)
  if [ -f "$NB/always-gfxmin" ]; then
    gm=$(/usr/bin/head -1 "$NB/always-gfxmin" 2>/dev/null | /usr/bin/tr -d ' \t\r\n')
    case "$gm" in ""|0*|*[!0-9]*|?????*) gm="";; esac
    if [ -n "$gm" ] && [ "$gm" -ge 300 ] && [ "$gm" -le 2000 ]; then
      $NVRAM navi48-gfxmin="$gm" 2>/dev/null; nsync
      echo "$(now) guard: GFX soft minimum written for the next boot (navi48-gfxmin=$gm)" >> "$LOG"
    else
      echo "$(now) guard: GFX soft minimum NOT written (nb/always-gfxmin holds no usable value)" >> "$LOG"
    fi
  fi
  # 958: the FCLK soft minimum, the same rule (the file holds MHz; only a usable value is written)
  if [ -f "$NB/always-fclkmin" ]; then
    fm=$(/usr/bin/head -1 "$NB/always-fclkmin" 2>/dev/null | /usr/bin/tr -d ' \t\r\n')
    case "$fm" in ""|0*|*[!0-9]*|?????*) fm="";; esac
    if [ -n "$fm" ] && [ "$fm" -ge 300 ] && [ "$fm" -le 2400 ]; then
      $NVRAM navi48-fclkmin="$fm" 2>/dev/null; nsync
      echo "$(now) guard: FCLK soft minimum written for the next boot (navi48-fclkmin=$fm)" >> "$LOG"
    else
      echo "$(now) guard: FCLK soft minimum NOT written (nb/always-fclkmin holds no usable value)" >> "$LOG"
    fi
  fi
  # 959: the PCIe ASPM-off switch, the same rule
  if [ -f "$NB/always-noaspm" ]; then
    $NVRAM navi48-noaspm=1 2>/dev/null; nsync
    echo "$(now) guard: PCIe ASPM-off switch written back to 1" >> "$LOG"
  fi
  # 960: the VCN power hint, the same rule. 961: the file holds up to four "0x" + hexadecimal words separated by commas (the
  # kernel checks each entry itself); only a text of that alphabet, at most 43 characters, starting with 0x, is written.
  if [ -f "$NB/always-vcnhint" ]; then
    vh=$(/usr/bin/head -1 "$NB/always-vcnhint" 2>/dev/null | /usr/bin/tr -d ' \t\r\n')
    case "$vh" in 0x*) ;; *) vh="";; esac
    case "$vh" in *[!0-9a-fA-Fx,]*|????????????????????????????????????????????*) vh="";; esac
    if [ -n "$vh" ]; then
      $NVRAM navi48-vcnhint="$vh" 2>/dev/null; nsync
      echo "$(now) guard: VCN power hint written for the next boot (navi48-vcnhint=$vh)" >> "$LOG"
    else
      echo "$(now) guard: VCN power hint NOT written (nb/always-vcnhint holds no usable value)" >> "$LOG"
    fi
  fi
  # 903: the user-queue off switch, the same rule
  if [ -f "$NB/always-nouserq" ]; then
    $NVRAM navi48-nouserq=1 2>/dev/null; nsync
    echo "$(now) guard: user-queue off switch written back to 1" >> "$LOG"
  fi
  # 902: the idle fix, the same rule (only after a verified boot, only while its file exists and holds a usable value)
  ixv=$(echo "$wasix" | /usr/bin/awk '{print $NF}')
  case "$ixv" in ""|0) ;; *) /bin/rm -f "$NB/idlex-strikes";; esac      # this boot ran with idle bits and is verified
  if [ -f "$NB/always-idlex" ]; then
    ixp=$(ixperm)
    if [ -n "$ixp" ]; then
      $NVRAM navi48-idlex="$ixp" 2>/dev/null; nsync
      echo "$(now) guard: idle fix written for the next boot (navi48-idlex=$ixp)" >> "$LOG"
    else
      echo "$(now) guard: idle fix NOT written (nb/always-idlex holds no usable value)" >> "$LOG"
    fi
  fi
}
receipt_wait() {      # good=1 when the desktop service wrote its success receipt for THIS boot within W2 seconds
  boot=$($SYSCTL -n kern.bootsessionuuid | /usr/bin/tr a-z A-Z)
  j=0; good=""
  while [ $j -lt $W2 ]; do
    if [ -n "$boot" ] && /usr/bin/grep -q "$boot" "$R" 2>/dev/null; then good=1; break; fi
    j=$((j+1)); $SLEEP 1
  done
}
prev=$(/usr/bin/head -1 "$NB/state" 2>/dev/null)
i=0; s=""; cleared=""; was=""; wasr=""; wasd=""; wasix=""
while [ $i -lt $W1 ]; do
  s=$($IOREG -r -c Navi48Bringup -d1 -l -w0 2>/dev/null | /usr/bin/grep -o '"Navi48,NativeBoot" = "[^"]*"')
  if [ -n "$s" ] && [ -z "$cleared" ]; then
    was=$($NVRAM navi48-nativeboot 2>/dev/null)
    wasr=$($NVRAM navi48-bootrates 2>/dev/null)
    wasd=$($NVRAM navi48-dp2boot 2>/dev/null)
    $NVRAM navi48-nativeboot=0 2>/dev/null; $NVRAM navi48-bootrates=0 2>/dev/null; $NVRAM navi48-dp2boot=0 2>/dev/null
    # 887: GFX clock gating (NVRAM navi48-gfxcg) is ONE boot per arming: the driver has read it by now; a boot that freezes later is followed by
    # one without it. A verified boot arms it again only while the flag file nb/always-gfxcg exists (arm()).
    $NVRAM navi48-gfxcg=0 2>/dev/null
    # 890: the IOSurface row alignment (NVRAM navi48-surfalign) is one boot per arming too: it changes every surface of the system for the
    # whole boot, so a boot that turns out bad is followed by one without it. Armed again only while nb/always-surfalign exists.
    $NVRAM navi48-surfalign=0 2>/dev/null
    # 891: the GFX clock switch (NVRAM navi48-gfxmax: no 200 MHz maximum at boot) is one boot per arming too: more clock is more power and
    # heat, so a boot that turns out bad is followed by a clamped one. Armed again only while nb/always-gfxmax exists.
    $NVRAM navi48-gfxmax=0 2>/dev/null
    # 893: the idle experiment bits (NVRAM navi48-idlex: scheduler pipe changes at boot) are one boot per arming and are NEVER armed again by
    # this guard: a boot that turns out bad is followed by one without them.
    wasix=$($NVRAM navi48-idlex 2>/dev/null)      # 897: was this an experiment boot? (read before it is cleared)
    $NVRAM navi48-idlex=0 2>/dev/null
    # 895: the early application allow-list (NVRAM navi48-applist: the keys the driver puts on its list at the start of the boot) is one
    # boot per arming too; written again only after a verified boot, while nb/always-applist exists.
    # 903: the user-queue off switch (NVRAM navi48-nouserq: application sessions on the shared kernel ring for this boot) is one boot per
    # arming too; armed again only after a verified boot, while nb/always-nouserq exists.
    $NVRAM navi48-nouserq=0 2>/dev/null
    # 906: the GFX soft minimum (NVRAM navi48-gfxmin, MHz) is one boot per arming too; armed again only after a verified boot, from the
    # value in nb/always-gfxmin (300..2000).
    $NVRAM navi48-gfxmin=0 2>/dev/null
    # 958: the FCLK soft minimum (NVRAM navi48-fclkmin, MHz) is one boot per arming too; armed again only after a verified boot, from the
    # value in nb/always-fclkmin (300..2400).
    $NVRAM navi48-fclkmin=0 2>/dev/null
    # 959: the PCIe ASPM-off switch (NVRAM navi48-noaspm) is one boot per arming too; armed again only after a verified boot, while
    # nb/always-noaspm exists.
    $NVRAM navi48-noaspm=0 2>/dev/null
    # 960 / 961: the VCN power hint (NVRAM navi48-vcnhint, "0x" + hexadecimal words, commas between) is one boot per arming too; armed again only after
    # a verified boot, from the value in nb/always-vcnhint.
    $NVRAM navi48-vcnhint=0 2>/dev/null
    # 908: the media power-down (NVRAM navi48-mmoff) is one boot per arming too; armed again only after a verified boot, while
    # nb/always-mmoff exists.
    $NVRAM navi48-mmoff=0 2>/dev/null
    $NVRAM navi48-applist=0 2>/dev/null; nsync
    cleared="after ${i}s at [$s], switches were [$was] [$wasr]"
  fi
  case "$s" in *pending*|*running*|*active*) [ -n "$att" ] || { echo attempted > "$NB/state"; att=1; };; esac      # 878: a native boot is under way
  case "$s" in *active*|*failed*|*off*) break;; esac   # a final state; "pending" / "running" = keep watching
  i=$((i+1)); $SLEEP 1
done
if [ -z "$cleared" ]; then
  was=$($NVRAM navi48-nativeboot 2>/dev/null)
  $NVRAM navi48-nativeboot=0 2>/dev/null; $NVRAM navi48-bootrates=0 2>/dev/null; $NVRAM navi48-dp2boot=0 2>/dev/null; $NVRAM navi48-gfxcg=0 2>/dev/null; $NVRAM navi48-surfalign=0 2>/dev/null; $NVRAM navi48-gfxmax=0 2>/dev/null; $NVRAM navi48-idlex=0 2>/dev/null; $NVRAM navi48-nouserq=0 2>/dev/null; $NVRAM navi48-gfxmin=0 2>/dev/null; $NVRAM navi48-fclkmin=0 2>/dev/null; $NVRAM navi48-noaspm=0 2>/dev/null; $NVRAM navi48-mmoff=0 2>/dev/null; $NVRAM navi48-applist=0 2>/dev/null
  nsync
  cleared="after ${i}s with no driver state, switch was [$was]"
fi
echo "$(now) guard: switched off $cleared; final kernel state after ${i}s [$s]" >> "$LOG"
[ -f "$NB/always" ] || exit 0
m=$($IOREG -r -c Navi48Bringup -d1 -l -w0 2>/dev/null | /usr/bin/grep -o '"Navi48,MainDisplay" = "[^"]*"')
# rc4p: a card whose profile is not proven yet (RX 9060 XT tester steps) has no qualified monitor at all: the foreign display's native
# boot IS its native boot. It is verified by the desktop service's receipt like any other, and a failed one counts as failed.
cp=$($IOREG -r -c Navi48Bringup -d1 -l -w0 2>/dev/null | /usr/bin/grep -o '"Navi48,CardProfile" = "[^"]*"')
case "$cp" in
  *'unproven profile'*) s=$(echo "$s" | /usr/bin/sed 's/failed:foreign-/failed:tester-/') ;;
  *) case "$m" in *'= "foreign'*) s="$s (foreign main)";; esac ;;
esac
case "$s" in
  *'(foreign main)'*|*failed:foreign-*)
    # 878: decided by the driver before anything was asked for or changed (cabling: the firmware lit a display the driver is not
    # qualified on). Not a failed native boot: the record is put back, the switches too - or re-armed when the record says the last
    # native boot was good. 879: the same for whatever the foreign display's own native boot ended in.
    [ -n "$prev" ] && echo "$prev" > "$NB/state" || /bin/rm -f "$NB/state"
    if [ "$prev" = verified ]; then
      arm
      echo "$(now) guard: the lit display is not the qualified one [$s]; this boot does not count. Last native boot was verified: switches armed for the next boot" >> "$LOG"
    else
      $NVRAM navi48-nativeboot=$(val "$was") 2>/dev/null; $NVRAM navi48-bootrates=$(val "$wasr") 2>/dev/null; $NVRAM navi48-dp2boot=$(val "$wasd") 2>/dev/null; nsync
      echo "$(now) guard: the lit display is not the qualified one [$s]; this boot does not count. Switches put back as they were [$(val "$was")] [$(val "$wasr")] [$(val "$wasd")] (record: ${prev:-none})" >> "$LOG"
    fi
    # rc5g: the display record is left alone (above), but when the foreign display's own native boot came up and the desktop service
    # verified it (receipt for this boot), the card switches are written back like after a qualified verified boot.
    case "$s" in
      *'= "active"'*)
        receipt_wait
        if [ -n "$good" ]; then
          echo "$(now) guard: foreign main display verified (receipt for $boot after ${j}s): card switches written back" >> "$LOG"
          card_switches
        else
          echo "$(now) guard: foreign main display: no success receipt for $boot within ${j}s; card switches stay 0" >> "$LOG"
        fi;;
    esac;;
  *active*)
    receipt_wait
    if [ -n "$good" ]; then
      $NVRAM navi48-nativeboot=1 2>/dev/null; nsync
      echo verified > "$NB/state"
      echo "$(now) guard: this native boot is verified (receipt for $boot after ${j}s): switch written back to 1 for the next boot" >> "$LOG"
      # 851 (N3): the driver's own rate transition (NVRAM navi48-bootrates). Written back to 1 unless THIS boot's transition is
      # still running or failed part-way (Navi48,BootRates "running: ..." / "failed: ..."): then the next boot leaves the rates
      # to the userland services again. A boot that froze or reset during the transition never gets here (no receipt).
      if [ -f "$NB/always-rates" ]; then
        r=$($IOREG -r -c Navi48Bringup -d1 -l -w0 2>/dev/null | /usr/bin/grep -o '"Navi48,BootRates" = "[^"]*"')
        case "$r" in
          *'"running'*|*'"failed'*) echo "$(now) guard: boot rates not written back [$r]" >> "$LOG";;
          *) $NVRAM navi48-bootrates=1 2>/dev/null; nsync
             echo "$(now) guard: boot rates written back to 1 [$r]" >> "$LOG";;
        esac
      fi
      # 859 (C3): the second display on DisplayPort (NVRAM navi48-dp2boot). Written back to 1 after every verified boot while the flag
      # file exists, so the layout is chosen by what is connected at each boot: with an HDMI display, or with no second DisplayPort
      # sink, the driver ignores the switch. A boot that failed in that stage gets no receipt and never comes here.
      if [ -f "$NB/always-dp2" ]; then
        $NVRAM navi48-dp2boot=1 2>/dev/null; nsync
        echo "$(now) guard: second-DisplayPort-display switch written back to 1" >> "$LOG"
      fi
      card_switches
    else
      # 899: an EXPERIMENT boot (navi48-idlex was not 0) that came up with a picture but was not verified (13 Nov 2026 10:09: its rate round
      # was refused, "thermal: too soon") is not a failed configuration either: the experiment is already cleared, so the switches of the
      # last verified boot are armed again for the next boot. No restart: this boot is usable.
      ixv=$(echo "$wasix" | /usr/bin/awk '{print $NF}')
      if [ "$prev" = verified ] && [ -n "$ixv" ] && [ "$ixv" != 0 ]; then
        arm
        if [ -f "$NB/always-applist" ]; then
          al=$($APPLIST 2>/dev/null | /usr/bin/head -1)
          case "$al" in ""|*[!0-9a-f,]*) ;; *) $NVRAM navi48-applist="$al" 2>/dev/null;; esac
        fi
        nsync
        echo healed > "$NB/state"
        echo "$(now) guard: kernel active but no success receipt for $boot within ${j}s on an idle-experiment boot ($ixv): the experiment is cleared, the switches of the last verified boot are armed for the next boot" >> "$LOG"
      else
      echo failed > "$NB/state"
      echo "$(now) guard: kernel active but no success receipt for $boot within ${j}s: the switch stays 0" >> "$LOG"
      fi
    fi;;
  *needs-native*|*'"off"'*)
    if [ "$prev" = verified ]; then
      arm
      echo healed > "$NB/state"
      echo "$(now) guard: no native boot this time [$s], but the last one was verified (a lost switch, e.g. a forced reset): switches re-armed ONCE for the next boot" >> "$LOG"
      # 889: ... a boot that still lost its switch restarts itself ONCE, cleanly, so the user never has to work on the broken screen: the
      # record is "healed" now, so the next boot cannot come here again. Only for the broken layout ("needs-native"), and not while the
      # file nb/no-auto-restart exists.
      case "$s" in *needs-native*)
        if [ ! -f "$NB/no-auto-restart" ]; then
          echo "$(now) guard: restarting cleanly now so that the re-armed switches are used (once)" >> "$LOG"
          nsync
          $RESTART
        fi;;
      esac
    else
      echo "$(now) guard: no native boot this time [$s]: the switch stays 0 (record: ${prev:-none}); re-arm with c4/hb/rearm.scpt" >> "$LOG"
    fi;;
  *)
    # 897: a boot that ran an idle EXPERIMENT (NVRAM navi48-idlex was not 0) and failed is not a failed configuration: the experiment is
    # already cleared, so the switches of the last verified boot are armed again and the machine restarts cleanly ONCE (13 Nov 2026: two
    # experiment boots ended in "failed:native-open" / no picture and the user had to go through the backup EFI).
    ixv=$(echo "$wasix" | /usr/bin/awk '{print $NF}')
    if [ "$prev" = verified ] && [ -n "$ixv" ] && [ "$ixv" != 0 ]; then
      case "$s" in *failed*)
        arm
        if [ -f "$NB/always-applist" ]; then      # the early application allow-list too (the same check as after a verified boot)
          al=$($APPLIST 2>/dev/null | /usr/bin/head -1)
          case "$al" in ""|*[!0-9a-f,]*) ;; *) $NVRAM navi48-applist="$al" 2>/dev/null;; esac
        fi
        echo healed > "$NB/state"
        echo "$(now) guard: the idle experiment $ixv failed [$s]; it is cleared, the switches of the last verified boot are armed again" >> "$LOG"
        ixstrike "$ixv"      # 902
        if [ ! -f "$NB/no-auto-restart" ]; then
          echo "$(now) guard: restarting cleanly now, without the experiment (once)" >> "$LOG"
          nsync
          $RESTART
        fi
        exit 0;;
      esac
    fi
    case "$s" in *failed*) echo failed > "$NB/state";; esac
    echo "$(now) guard: no native boot this time [$s]: the switch stays 0; re-arm with c4/hb/rearm.scpt" >> "$LOG";;
esac
