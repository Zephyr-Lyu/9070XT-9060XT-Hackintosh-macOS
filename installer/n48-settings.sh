#!/bin/sh
# n48-settings.sh - "RDNA4 Settings": the driver's user settings in one small window, no Terminal knowledge needed.
# Shows the current state, offers a few presets, writes ONLY the driver's own NVRAM keys (navi48-fan-zero, navi48-fan-curve)
# through macOS's own administrator dialog (the user types their password there; this script never sees it).
# Settings take effect at the next restart. Double-click it, or: sh n48-settings.sh
set -u
PATH=/usr/bin:/bin:/usr/sbin:/sbin

# Presets (hotspot C : fan %). Every one passes the kernel's rules (n48_fan_pure.h: rising temperatures, speeds never
# falling, last point >= 50 % and <= 95 C) and the limits of a stock RX 9070 XT board (25..100 C, 30..100 %).
# The kernel checks them again against the board it runs on and refuses anything outside that board's own limits.
# RX 9060 XT "Step 4: desktop": the engines step plus the native-boot switch. rc4p: the boot guard writes the switch back after every
# boot it VERIFIED (nb/always, installed for this card), so the step stays on while it works; a boot that fails is followed by one without it.
STEP4_NVRAM="navi48-n44=17 navi48-nativeboot=1"
# rc4p: Step 5 = Step 4 without the 200 MHz graphics-clock maximum (NVRAM navi48-gfxmax, kernel 0.1.7); Step 6 = Step 5 plus the idle
# fix of the RX 9070 XT (navi48-idlex=680, clock gating). Each is ONE boot per arming; the guard arms it again after a verified boot
# while its flag file exists. Every other choice removes the flag files (and the guard's record, so a lower step is not "healed" back).
NB=/usr/local/navi48/nb
CLOCK_OFF="/usr/sbin/nvram navi48-gfxmax=0; /usr/sbin/nvram navi48-gfxcg=0; /usr/sbin/nvram navi48-idlex=0"
# rc4r: Step 7 = Step 6 plus hardware video (NVRAM navi48-gva=1 and navi48-vcnrt=2, as on the RX 9070 XT; kernel 0.1.9 admits the video
# engine's power window on a monitor other than the qualified one). These two are not one-boot switches: every other step writes them to 0.
VIDEO_OFF="/usr/sbin/nvram navi48-gva=0; /usr/sbin/nvram navi48-vcnrt=0"
FLAGS_OFF="/bin/rm -f $NB/always-gfxmax $NB/always-gfxcg $NB/always-idlex $NB/always-idlex.off $NB/idlex-strikes"
QUIET="45:30,60:35,70:45,80:60,90:80"
COOL="40:35,55:50,65:65,75:80,85:100"

state=$(ioreg -r -c Navi48Bringup -l 2>/dev/null | sed -n 's/.*"Navi48,FanSettings" = "\(.*\)"/\1/p' | head -1)
policy=$(ioreg -r -c Navi48Bringup -l 2>/dev/null | sed -n 's/.*"Navi48,FanPolicy" = "\(.*\)"/\1/p' | head -1)
curve=$(nvram navi48-fan-curve 2>/dev/null | cut -f2-)
zero=$(nvram navi48-fan-zero 2>/dev/null | cut -f2-)
now="Automatic (the card's own setting)"
[ "$curve" = "$QUIET" ] && now="Quiet"
[ "$curve" = "$COOL" ] && now="Cool"
[ -n "$curve" ] && [ "$curve" != "$QUIET" ] && [ "$curve" != "$COOL" ] && now="Custom curve ($curve)"
always=""; [ "$zero" = "0" ] && always=" + fans always on"
# RX 9060 XT (Navi 44, not proven yet): the tester's step, NVRAM navi48-n44 (the driver reads it at boot; nothing = identify only).
profile=$(ioreg -r -c Navi48Bringup -l 2>/dev/null | sed -n 's/.*"Navi48,CardProfile" = "\(.*\)"/\1/p' | head -1)
n44=""; step_item=""
case "$profile" in *"unproven profile"*)   # a card whose profile is not proven yet (RX 9060 XT)
  n44=$(nvram navi48-n44 2>/dev/null | cut -f2-)
  reached=$(ioreg -r -c Navi48Bringup -l 2>/dev/null | sed -n 's/.*"Navi48,StageReachedName" = "\(.*\)"/\1/p' | head -1)
  psp=$(ioreg -r -c Navi48Bringup -l 2>/dev/null | sed -n 's/.*"PSP,Stage" = "\(.*\)"/\1/p' | head -1)
  nbsw=$(nvram navi48-nativeboot 2>/dev/null | cut -f2-)
  nbnow=$(ioreg -r -c Navi48Bringup -l 2>/dev/null | sed -n 's/.*"Navi48,NativeBoot" = "\(.*\)"/\1/p' | head -1)
  step_item=", \"RX 9060 XT test step\"" ;;
esac
# rc4q: on a card whose profile is not proven yet the fan choices are NOT offered: they write a generic fan request, and the driver would
# then probe a board table nobody has checked on that card (it could stop the power controller). Fans stay with the card's own firmware.
# rc7l: Safari's GPU path (nb/gpubundle-links.sh): on = /Library/GPUBundles/Navi48Metal.bundle links to its second name for Safari
SAFARI_DIR=/System/Library/CoreServices/CoreTypes.bundle/Contents/Library/RDNA4
case "$(readlink /Library/GPUBundles/Navi48Metal.bundle 2>/dev/null)" in "$SAFARI_DIR"/*) safari=on ;; *) safari=off ;; esac
[ -f "$NB/no-safari-gpu" ] && safari="switched off"
safari_item=", \"Safari on the card (now: $safari)\""
menu="{\"Automatic (recommended)\", \"Quiet\", \"Cool\", \"Fans always on (on / off)\"$safari_item, \"Details\"$step_item}"; menu_default="\"Automatic (recommended)\""
case "$profile" in *"unproven profile"*) menu="{\"RX 9060 XT test step\"$safari_item, \"Details\"}"; menu_default="\"RX 9060 XT test step\"" ;; esac
fanline="Current fan setting: $now$always"
case "$profile" in *"unproven profile"*) fanline="Fans: the card's own firmware controls them (fan settings are not offered on the RX 9060 XT yet)." ;; esac

choice=$(osascript <<EOF 2>/dev/null
set msg to "$fanline" & return & "Driver status: ${policy:-unknown}" & return & return & "A new setting takes effect after a restart."
choose from list $menu with title "RDNA4 Settings" with prompt msg default items {$menu_default}
EOF
)
[ -z "$choice" ] || [ "$choice" = "false" ] && exit 0

admin() {   # runs the nvram command(s) with macOS's own password dialog
  osascript -e "do shell script \"$1\" with administrator privileges with prompt \"RDNA4 Settings wants to save this setting.\"" >/dev/null 2>&1
}
safari_msg() { osascript -e "display dialog \"$1\" & return & return & \"Quit Safari and open it again for it to take effect (no restart needed).\" with title \"RDNA4 Settings\" buttons {\"OK\"} default button 1" >/dev/null 2>&1; }
done_msg() { osascript -e "display dialog \"$1\" & return & return & \"Restart the Mac for it to take effect.\" with title \"RDNA4 Settings\" buttons {\"OK\"} default button 1" >/dev/null 2>&1; }

case "$choice" in
  "Automatic (recommended)") admin "/usr/sbin/nvram -d navi48-fan-curve" && done_msg "Fans: automatic (the card's own curve)." ;;
  "Quiet")                admin "/usr/sbin/nvram navi48-fan-curve=$QUIET" && done_msg "Fans: quiet curve." ;;
  "Cool")                 admin "/usr/sbin/nvram navi48-fan-curve=$COOL" && done_msg "Fans: cool curve (they spin faster)." ;;
  "Fans always on (on / off)")
      if [ "$zero" = "0" ]; then admin "/usr/sbin/nvram navi48-fan-zero=1" && done_msg "Fans may stop again while the card is cool (the card's default)."
      else admin "/usr/sbin/nvram navi48-fan-zero=0" && done_msg "Fans never stop now."; fi ;;
  "RX 9060 XT test step")
      cur="identify only"; [ "$n44" = "5" ] && cur="step 1 (PSP)"; [ "$n44" = "9" ] && cur="step 2 (SMU)"; [ "$n44" = "17" ] && cur="step 3 (engines)"
      if [ "$n44" = "17" ] && { [ "$nbsw" = "1" ] || [ "$nbnow" = "active" ]; }; then
        cur="step 4 (desktop)"; [ -f "$NB/always-gfxmax" ] && cur="step 5 (desktop, full graphics clock)"; [ -f "$NB/always-idlex" ] && cur="step 6 (desktop, full clock, idle fix)"; [ -f "$NB/always-idlex" ] && [ "$(nvram navi48-gva 2>/dev/null | cut -f2-)" = "1" ] && cur="step 7 (step 6 + hardware video)"
        [ "$nbsw" = "1" ] && cur="$cur, armed for the next restart"
      fi
      pick=$(osascript <<EOF 2>/dev/null
set msg to "Current step: $cur" & return & "Last boot reached: ${reached:-nothing yet}  /  PSP: ${psp:-not run}  /  desktop step: ${nbnow:-not run}" & return & return & "Each step runs at the next restart. After it, run RDNA4 Report and send the zip from the Desktop (the driver's log is inside; no Terminal needed)." & return & return & "Steps 4 - 6 stay on after a boot that worked. If the screen stays black or the Mac hangs, restart once more: the step is off and the normal desktop is back. Steps 5 and 6 let the graphics clock rise: more speed, more heat and fan noise; if the Mac misbehaves, choose Step 4 again. Step 7 lets the card decode video (experimental): if the picture breaks when a video starts, restart and choose Step 6." & return & return & "If the Mac does not start: in the OpenCore boot menu choose Reset NVRAM (back to identify only)."
choose from list {"Identify only (safe)", "Step 1: PSP (security processor firmware)", "Step 2: SMU (power management, graphics clock capped at 200 MHz)", "Step 3: engines (graphics, SDMA, MES self-test)", "Step 4: desktop (the card drives the display, Metal on, clock capped at 200 MHz)", "Step 5: desktop + full graphics clock (no 200 MHz cap)", "Step 6: Step 5 + idle power fix (clock drops when idle)", "Step 7: Step 6 + hardware video (experimental)"} with title "RDNA4 Settings - RX 9060 XT test step" with prompt msg
EOF
)
      case "$pick" in
        # the desktop switch is written to 0 (never deleted: on some boards a deleted variable comes back) by every other step
        "Identify only (safe)") admin "/usr/sbin/nvram navi48-nativeboot=0; $CLOCK_OFF; $VIDEO_OFF; $FLAGS_OFF $NB/state; /usr/sbin/nvram -d navi48-n44; /usr/bin/true" && done_msg "RX 9060 XT: identify only." ;;
        "Step 1: PSP"*)  admin "/usr/sbin/nvram navi48-nativeboot=0; $CLOCK_OFF; $VIDEO_OFF; $FLAGS_OFF $NB/state; /usr/sbin/nvram navi48-n44=5" && done_msg "RX 9060 XT: step 1 (PSP) at the next restart." ;;
        "Step 2: SMU"*) admin "/usr/sbin/nvram navi48-nativeboot=0; $CLOCK_OFF; $VIDEO_OFF; $FLAGS_OFF $NB/state; /usr/sbin/nvram navi48-n44=9" && done_msg "RX 9060 XT: step 2 (SMU) at the next restart." ;;
        "Step 3: engines"*) admin "/usr/sbin/nvram navi48-nativeboot=0; $CLOCK_OFF; $VIDEO_OFF; $FLAGS_OFF $NB/state; /usr/sbin/nvram navi48-n44=17" && done_msg "RX 9060 XT: step 3 (engines) at the next restart." ;;
        "Step 4: desktop"*)
          cmd=""; for kv in $STEP4_NVRAM; do cmd="$cmd /usr/sbin/nvram $kv &&"; done
          admin "$cmd $CLOCK_OFF; $VIDEO_OFF; $FLAGS_OFF; /usr/sbin/nvram -s; /usr/bin/true" && done_msg "RX 9060 XT: step 4 (desktop) at the next restart. It stays on after a boot that worked." ;;
        "Step 5: desktop"*)
          cmd=""; for kv in $STEP4_NVRAM navi48-gfxmax=1; do cmd="$cmd /usr/sbin/nvram $kv &&"; done
          admin "$cmd /usr/sbin/nvram navi48-gfxcg=0; /usr/sbin/nvram navi48-idlex=0; $VIDEO_OFF; $FLAGS_OFF; /usr/bin/touch $NB/always-gfxmax; /bin/chmod 644 $NB/always-gfxmax; /usr/sbin/nvram -s; /usr/bin/true" && done_msg "RX 9060 XT: step 5 (desktop, full graphics clock) at the next restart. Expect more speed, heat and fan noise. After the restart wait 2 minutes, use the Mac a little, then run RDNA4 Report." ;;
        "Step 6: Step 5"*)
          cmd=""; for kv in $STEP4_NVRAM navi48-gfxmax=1 navi48-gfxcg=1 navi48-idlex=680; do cmd="$cmd /usr/sbin/nvram $kv &&"; done
          admin "$cmd $VIDEO_OFF; $FLAGS_OFF; /usr/bin/touch $NB/always-gfxmax $NB/always-gfxcg; echo 680 > $NB/always-idlex; /bin/chmod 644 $NB/always-gfxmax $NB/always-gfxcg $NB/always-idlex; /usr/sbin/nvram -s; /usr/bin/true" && done_msg "RX 9060 XT: step 6 (desktop, full clock, idle fix) at the next restart. After the restart wait 2 minutes, use the Mac a little, then run RDNA4 Report." ;;
        "Step 7: Step 6"*)
          cmd=""; for kv in $STEP4_NVRAM navi48-gfxmax=1 navi48-gfxcg=1 navi48-idlex=680 navi48-gva=1 navi48-vcnrt=2; do cmd="$cmd /usr/sbin/nvram $kv &&"; done
          admin "$cmd $FLAGS_OFF; /usr/bin/touch $NB/always-gfxmax $NB/always-gfxcg; echo 680 > $NB/always-idlex; /bin/chmod 644 $NB/always-gfxmax $NB/always-gfxcg $NB/always-idlex; /usr/sbin/nvram -s; /usr/bin/true" && done_msg "RX 9060 XT: step 7 (step 6 + hardware video) at the next restart. After the restart wait 2 minutes, then play a video (QuickTime Player with a local H.264 / HEVC file, and a YouTube video in Safari) for a minute each, then run RDNA4 Report. If the picture breaks when a video starts: restart and choose Step 6." ;;
      esac ;;
  "Safari on the card"*)
      # at once, no restart: the guard helper makes / takes back the links (Safari picks the change up when it is opened again)
      SAFARI_RUN="N48G_DIR=$NB /bin/sh $NB/gpubundle-links.sh"
      if [ -f "$NB/no-safari-gpu" ] || [ "$safari" = off ]; then
        admin "/bin/rm -f $NB/no-safari-gpu; $SAFARI_RUN" && safari_msg "Safari draws and decodes H.264 / HEVC on the card again."
      else
        admin "/usr/bin/touch $NB/no-safari-gpu; /bin/chmod 644 $NB/no-safari-gpu; $SAFARI_RUN" && safari_msg "Safari draws and decodes video in software now (the other apps still use the card)."
      fi ;;
  "Details") osascript -e "display dialog \"${state:-The driver reported no fan setting on this boot.}\" with title \"RDNA4 Settings - details\" buttons {\"OK\"} default button 1" >/dev/null 2>&1 ;;
esac
