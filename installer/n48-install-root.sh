#!/bin/sh
# n48-install-root.sh - the privileged part of "RDNA4 Install" / "RDNA4 Uninstall". Run by the GUI through macOS's administrator dialog.
#
#   n48-install-root.sh find-efi            list EFI partitions that hold OpenCore (one per line: <device>\t<mount point>)
#   n48-install-root.sh release-efi         unmount the EFI partitions find-efi mounted (install / update / uninstall do it themselves)
#   n48-install-root.sh plan <efi-mount> <release-dir>      what install would change, in plain words; changes nothing
#   n48-install-root.sh install <efi-mount> <release-dir>
#   n48-install-root.sh update-plan <efi-mount> <release-dir>   what an update of an installed driver would change; changes nothing (rc7f)
#   n48-install-root.sh update <efi-mount> <release-dir>        replace an installed driver's files by this release's, in place (rc7f)
#   n48-install-root.sh driver-efi          the EFI(s) whose Navi48Bringup is the kext running now (the GUI's first choice)
#   n48-install-root.sh installed           "installed <Metal version>" or "not-installed" (no root needed)
#   n48-install-root.sh uninstall
#   n48-install-root.sh manifest <efi-mount> write only the desktop service's manifest (for a manual install, see README-INSTALL.md;
#                                            run again after replacing a driver file or updating macOS)
#   n48-install-root.sh system-video <release-dir>   the optional system-volume step on its own (install runs it too): needs an
#                                            installer receipt and authenticated root off; run again after a macOS update
#   n48-install-root.sh system-video-remove  remove the system-volume copies again (uninstall runs it too)
#
# Changes ONLY what the receipt lists: our kexts in EFI/OC/Kexts (+ Lilu / AMFIAnchor if the EFI has none), their Kernel -> Add
# entries and our boot-args in config.plist (after a dated backup next to it), our files under /Library and /usr/local/navi48,
# the driver's own NVRAM keys, Booter -> Quirks -> ResizeAppleGpuBars = 10 (rc6b). Never: SIP, other kexts, other config.plist
# sections, the user's own anchors, a restart.
# Uninstall records the EFI device in the receipt for new installs; for older receipts it finds the EFI by the unique backup name.
# It validates the backup and restores config.plist before removing any driver file. If the receipt cannot be resolved, nothing is removed.
# Testing: N48_ROOT=<dir> puts every system path under <dir>; N48_FAKE=1 replaces diskutil / nvram / kmutil / launchctl by log lines.
# Fake mode only: N48_SYSVOL=<dir> stands for the mounted system volume, N48_AUTHROOT=disabled|enabled for csrutil's answer (default
# enabled), N48_FAKE_BLESS_FAIL=1 makes the snapshot fail, N48_SIGN_TOOL=<script> replaces n48-sign.sh (installer/tests).
# The system volume is changed only by the optional "system video" step (see sysvideo_* below); never with --last-sealed-snapshot.
set -eu
PATH=/usr/bin:/bin:/usr/sbin:/sbin
HERE=$(cd "$(dirname "$0")" && pwd)
R=${N48_ROOT:-}
PB=/usr/libexec/PlistBuddy
GUID=7C436110-AB2A-4BBB-A880-FE41995C9F82
STATE="$R/Library/Application Support/RDNA4"
RECEIPT="$STATE/receipt.txt"
log() { echo "rdna4: $*"; }
die() { echo "rdna4: ERROR: $*" >&2; exit 1; }
sys() { if [ "${N48_FAKE:-0}" = 1 ]; then log "(fake) $*"; else "$@"; fi; }
note() { echo "$1	$2" >> "$RECEIPT"; }     # receipt line: <kind>\t<value>
note_once() { awk -F'\t' -v k="$1" -v v="$2" '$1==k && $2==v {f=1} END {exit !f}' "$RECEIPT" 2>/dev/null || note "$1" "$2"; }
SIGN="$HERE/n48-sign.sh"
[ "${N48_FAKE:-0}" = 1 ] && [ -n "${N48_SIGN_TOOL:-}" ] && SIGN=$N48_SIGN_TOOL

[ "$(id -u)" = 0 ] || [ "${N48_FAKE:-0}" = 1 ] || [ "${1:-}" = installed ] || die "must run as administrator (through the installer)"   # rc7f: "installed" only reads

# ---------- EFI ----------
find_efi() {
  if [ "${N48_FAKE:-0}" = 1 ]; then
    [ -n "${N48_EFI:-}" ] && printf '%s\t%s\n' "${N48_EFI_DEVICE:-fake}" "$N48_EFI"
    [ -n "${N48_EFI2:-}" ] && printf '%s\t%s\n' "${N48_EFI2_DEVICE:-fake}" "$N48_EFI2"
    return 0
  fi
  for dev in $(diskutil list | awk '/EFI/ {print $NF}' | grep '^disk'); do
    mp=$(efi_mount_of "$dev"); ours=0
    if [ -z "$mp" ]; then diskutil mount "$dev" >/dev/null 2>&1 || continue; ours=1; mp=$(efi_mount_of "$dev"); fi
    if [ -n "$mp" ] && [ -f "$mp/EFI/OC/config.plist" ] && [ -f "$mp/EFI/OC/OpenCore.efi" ]; then
      printf '%s\t%s\n' "$dev" "$mp"
      [ "$ours" = 1 ] && efi_note_mounted "$dev"
    elif [ "$ours" = 1 ]; then diskutil unmount "$dev" >/dev/null 2>&1 || true   # not an OpenCore EFI: back to how it was, at once
    fi
  done
  return 0
}

# A mounted EFI partition is a FAT volume: it has no owners, so every program of the logged-in user can change the files the Mac
# starts from. The search above has to mount the EFIs to look into them; what it mounted is written down (device names, in a file
# only root writes, gone at a restart) and unmounted again: the EFIs that were not chosen as soon as the plan is shown, the chosen
# one when install / update / uninstall ends (or by "release-efi" when the user cancels). An EFI that was mounted before the search
# is never unmounted here. stdout stays clean: find-efi's output is read by the installer app line by line.
EFI_REC="$R/private/var/run/rdna4-efi-mounted"
efi_mount_of() {   # $1 device -> its mount point ("" = not mounted)
  if [ "${N48_FAKE:-0}" = 1 ]; then
    if [ "$1" = "${N48_EFI_DEVICE:-fake}" ]; then printf '%s\n' "${N48_EFI:-}"; elif [ "$1" = "${N48_EFI2_DEVICE:-fake}" ]; then printf '%s\n' "${N48_EFI2:-}"; fi
    return 0
  fi
  diskutil info "$1" 2>/dev/null | awk -F': *' '/Mount Point/ {print $2}'
}
efi_rec_ok() {   # the list is a plain file that root wrote (fake mode: this user)
  [ -f "$EFI_REC" ] && [ ! -L "$EFI_REC" ] || return 1
  [ "${N48_FAKE:-0}" = 1 ] || [ "$(stat -f %u "$EFI_REC")" = 0 ]
}
efi_note_mounted() {
  mkdir -p "$(dirname "$EFI_REC")"
  if [ -e "$EFI_REC" ] || [ -L "$EFI_REC" ]; then efi_rec_ok || rm -f "$EFI_REC"; fi
  ( umask 077; printf '%s\n' "$1" >> "$EFI_REC" )
}
efi_release() {   # $1 = a mount point to keep mounted ("" = none), $2 = quiet ("" = say what happened)
  efi_rec_ok || return 0
  rel_keep=${1:-}; rel_quiet=${2:-}; rel_left=
  for dev in $(sort -u "$EFI_REC"); do
    case "$dev" in disk[0-9]*s[0-9]*|fake-disk[0-9]*s[0-9]*) ;; *) continue ;; esac
    rel_mp=$(efi_mount_of "$dev")
    [ -n "$rel_mp" ] || continue                                   # unmounted by someone else already
    if [ -n "$rel_keep" ] && [ "$rel_mp" = "$rel_keep" ]; then rel_left="$rel_left $dev"; continue; fi
    if [ "${N48_FAKE:-0}" = 1 ]; then rel_ok=1; [ -n "$rel_quiet" ] || log "(fake) diskutil unmount $dev"
    elif diskutil unmount "$dev" >/dev/null 2>&1; then rel_ok=1; else rel_ok=0; fi
    [ -n "$rel_quiet" ] && continue
    if [ "$rel_ok" = 1 ]; then log "the EFI partition $dev is unmounted again (this installer had mounted it)"
    else log "note: the EFI partition $dev is in use and stays mounted until you eject it or restart"; fi
  done
  rm -f "$EFI_REC"
  for dev in $rel_left; do efi_note_mounted "$dev"; done
  return 0
}
with_efi_release() {   # $1 = mount to keep ("" = none), $2 = quiet flag, rest = the command: run it, then release whatever happened
  wr_keep=$1; wr_quiet=$2; shift 2
  # NOT "if ( ... )" and not "( ... ) || ...": inside a condition the shell ignores "set -e", and the command would run on after
  # a failed step. A plain subshell with its own "set -e" stops at the first failure exactly as before.
  set +e
  ( set -e; "$@" )
  wr_rc=$?
  set -e
  efi_release "$wr_keep" "$wr_quiet"
  return "$wr_rc"
}

receipt_value() { awk -F'\t' -v key="$1" '$1==key {print $2; exit}' "$RECEIPT"; }

disk_info() {   # $1 = device or mount point, $2 = diskutil -plist key
  if [ "${N48_FAKE:-0}" = 1 ]; then return 1; fi
  diskutil info -plist "$1" 2>/dev/null | plutil -extract "$2" raw -o - - 2>/dev/null
}

map_efi_path() {   # map a path under the recorded mount to the mount found now
  p=$1
  case "$p" in
    "$RECORDED_EFI"/*) printf '%s/%s\n' "$EFI" "${p#"$RECORDED_EFI"/}" ;;
    *) printf '%s\n' "$p" ;;
  esac
}

resolve_receipt_efi() {
  RECORDED_EFI=$(receipt_value efi)
  old_backup=$(receipt_value config-backup)
  backup_name=${old_backup##*/}
  want_dev=$(receipt_value efi-device)
  want_uuid=$(receipt_value efi-uuid)
  want_pu=$(receipt_value efi-partuuid)   # rc7f: the GPT partition UUID; FAT volume UUIDs repeat on cloned EFIs, disk numbers change per boot
  [ -n "$RECORDED_EFI" ] || die "receipt has no EFI mount point"
  [ -n "$backup_name" ] || die "receipt has no config backup"

  EFI=
  if [ -f "$old_backup" ]; then
    if [ -n "$want_pu" ]; then [ "$(disk_info "$RECORDED_EFI" DiskUUID || true)" = "$want_pu" ] && EFI=$RECORDED_EFI
    elif [ "${N48_FAKE:-0}" = 1 ] || [ -z "$want_dev" ] || [ "$(disk_info "$RECORDED_EFI" DeviceIdentifier || true)" = "$want_dev" ]; then
      EFI=$RECORDED_EFI
    fi
  fi
  if [ -z "$EFI" ]; then
    scan="$work/efi-candidates"
    found="$work/efi-found"
    : > "$found"
    find_efi > "$scan"

    if [ -n "$want_pu" ]; then
      while IFS='	' read -r dev mount; do
        [ "$(disk_info "$mount" DiskUUID || true)" = "$want_pu" ] && printf '%s\t%s\n' "$dev" "$mount" >> "$found"
      done < "$scan"
    elif [ -n "$want_dev" ]; then
      while IFS='	' read -r dev mount; do
        [ "$dev" = "$want_dev" ] && printf '%s\t%s\n' "$dev" "$mount" >> "$found"
      done < "$scan"
    fi

    if [ ! -s "$found" ] && [ -n "$want_uuid" ]; then
      while IFS='	' read -r dev mount; do
        have_uuid=$(disk_info "$mount" VolumeUUID || true)
        [ "$have_uuid" = "$want_uuid" ] && printf '%s\t%s\n' "$dev" "$mount" >> "$found"
      done < "$scan"
    fi

    if [ ! -s "$found" ]; then
      while IFS='	' read -r dev mount; do
        [ -f "$mount/EFI/OC/$backup_name" ] && printf '%s\t%s\n' "$dev" "$mount" >> "$found"
      done < "$scan"
    fi

    n=$(wc -l < "$found" | tr -d ' ')
    [ "$n" -eq 1 ] || die "cannot identify the EFI partition holding $backup_name (found $n candidates)"
    IFS='	' read -r efi_dev EFI < "$found"
  fi

  CFG="$EFI/EFI/OC/config.plist"
  BAK="$EFI/EFI/OC/$backup_name"
  [ -f "$CFG" ] || die "OpenCore config.plist is missing on $EFI"
  [ -f "$BAK" ] || die "the pre-install config backup ($backup_name) is missing on $EFI: nothing changed"
  log "EFI resolved at $EFI (${efi_dev:-mounted path})"
}

# ---------- config.plist (PlistBuddy, one command per call: many -c in one call abort on macOS 26) ----------
pb() { $PB -c "$1" "$CFG" >/dev/null 2>&1; }
pbq() { $PB -c "$1" "$CFG" 2>/dev/null; }
kext_index() {   # index of the Kernel -> Add entry whose BundlePath is $1, or -1
  n=$(pbq "Print :Kernel:Add" | grep -c "BundlePath = " || true); i=0
  while [ $i -lt "$n" ]; do [ "$(pbq "Print :Kernel:Add:$i:BundlePath")" = "$1" ] && { echo $i; return; }; i=$((i + 1)); done
  echo -1
}
kext_count() { pbq "Print :Kernel:Add" | grep -c "BundlePath = " || true; }
add_kext_entry() {   # $1 index (insert position), $2 BundlePath, $3 ExecutablePath ('' = codeless), $4 MinKernel, $5 MaxKernel
  pb "Add :Kernel:Add:$1 dict" || die "config.plist: cannot add a Kernel -> Add entry"
  e=":Kernel:Add:$1"
  pb "Add $e:Arch string Any"; pb "Add $e:BundlePath string $2"; pb "Add $e:Comment string RDNA4 driver"
  pb "Add $e:Enabled bool true"; pb "Add $e:ExecutablePath string $3"; pb "Add $e:MaxKernel string $5"
  pb "Add $e:MinKernel string $4"; pb "Add $e:PlistPath string Contents/Info.plist"
  [ "$(pbq "Print $e:BundlePath")" = "$2" ] || die "config.plist: entry for $2 did not stick"
}
ensure_kext() {   # $1 BundlePath $2 ExecutablePath $3 Min $4 Max $5 position: "after:<BundlePath>" or "end"
  i=$(kext_index "$1")
  if [ "$i" -ge 0 ]; then pb "Set :Kernel:Add:$i:Enabled true"; log "config: $1 already listed, enabled"; return; fi
  case "$5" in
    after:*) a=$(kext_index "${5#after:}"); [ "$a" -ge 0 ] || die "config: ${5#after:} missing before $1"; pos=$((a + 1)) ;;
    first) pos=0 ;;   # Lilu: every Lilu plugin already in the list must load after it
    *) pos=$(kext_count) ;;
  esac
  add_kext_entry "$pos" "$1" "$2" "$3" "$4"; note config-kext "$1"; log "config: added $1 at $pos"
}
# Only sensor packages carry this plugin. A pre-existing user entry or file
# belongs to its owner. Record our path under the original EFI mount for uninstall.
smc_gpu_plan() {
  SMC_GPU=; SMC_GPU_FILE=; SMC_GPU_SKIP=
  [ "$card" = navi44 ] && [ -d "$P/EFI-Kexts/SMCNavi48GPU.kext" ] || return 0
  smc_index=$(kext_index VirtualSMC.kext)
  if [ "$smc_index" -lt 0 ] || [ "$(pbq "Print :Kernel:Add:$smc_index:Enabled" || true)" != true ] ||
     [ ! -f "$EFI/EFI/OC/Kexts/VirtualSMC.kext/Contents/MacOS/VirtualSMC" ]; then
    SMC_GPU_SKIP='GPU temperature sync requires an enabled VirtualSMC.kext on this EFI.'
    return 0
  fi
  smc_path="$EFI/EFI/OC/Kexts/SMCNavi48GPU.kext"
  SMC_GPU_FILE=$smc_path
  smc_owned=
  if [ -f "$RECEIPT" ]; then
    smc_mount=$(receipt_value efi)
    SMC_GPU_FILE="${smc_mount:-$EFI}/EFI/OC/Kexts/SMCNavi48GPU.kext"
    if awk -F '\t' -v f="$SMC_GPU_FILE" '$1=="efi-file" && $2==f {found=1} END {exit !found}' "$RECEIPT"; then smc_owned=1; fi
  fi
  plugin_index=$(kext_index SMCNavi48GPU.kext)
  if [ -z "$smc_owned" ] && { [ "$plugin_index" -ge 0 ] || [ -e "$smc_path" ] || [ -L "$smc_path" ]; }; then
    SMC_GPU_SKIP='Found a manually installed SMCNavi48GPU.kext. Keeping the existing plugin and settings.'
    return 0
  fi
  if [ "$plugin_index" -ge 0 ] && { [ "$plugin_index" -le "$smc_index" ] || [ "$(pbq "Print :Kernel:Add:$plugin_index:Enabled" || true)" != true ]; }; then
    SMC_GPU_SKIP='GPU temperature sync needs SMCNavi48GPU enabled after VirtualSMC in Kernel -> Add.'
    return 0
  fi
  SMC_GPU=SMCNavi48GPU.kext
}

smc_gpu_config() {
  [ -n "$SMC_GPU" ] || return 0
  if [ "$(kext_index "$SMC_GPU")" -lt 0 ]; then
    ensure_kext "$SMC_GPU" Contents/MacOS/SMCNavi48GPU 20.0.0 "" after:VirtualSMC.kext
  fi
}
bootargs_merge() {   # replace / append tokens key=value; keep everything else the user has
  path=":NVRAM:Add:$GUID:boot-args"
  cur=$(pbq "Print $path" || true)
  [ -n "$(pbq "Print :NVRAM:Add:$GUID" || true)" ] || pb "Add :NVRAM:Add:$GUID dict" || die "config: no NVRAM -> Add"
  # this driver's own earlier switches (navi48*, rdna4-*) are replaced by the card's default set; every other boot-arg stays
  new=" $(printf '%s' "$cur" | tr ' ' '\n' | grep -v -E '^(navi48|rdna4-)' | tr '\n' ' ') "
  # rc6q: the RX 9060 XT desktop step from the boot-args (navi48-n44=18, READ FIRST) is the user's own line, not one of the card's
  # defaults: an install must not take it away (a tester's report, 3 Dec 2026: gone after every reinstall)
  if [ "${card:-}" = navi44 ] && printf ' %s ' "$cur" | grep -q ' navi48-n44=18 '; then new="${new}navi48-n44=18 "; fi
  for t in "$@"; do
    k=${t%%=*}
    new=$(printf '%s' "$new" | sed -E "s/ $k(=[^ ]*)? / /g")
    new="$new$t "
  done
  new=$(printf '%s' "$new" | sed -E 's/^ +//; s/ +$//; s/  +/ /g')
  if [ -z "$cur" ] && ! pbq "Print $path" >/dev/null; then pb "Add $path string $new"; else pb "Set $path $new"; fi
  [ "$(pbq "Print $path")" = "$new" ] || die "config: boot-args did not stick"
  note config-bootargs-before "$cur"
  # OpenCore only overwrites an NVRAM variable that is listed in NVRAM -> Delete
  if ! pbq "Print :NVRAM:Delete:$GUID" | grep -qx " *boot-args"; then
    pbq "Print :NVRAM:Delete:$GUID" >/dev/null || pb "Add :NVRAM:Delete:$GUID array"
    pb "Add :NVRAM:Delete:$GUID:0 string boot-args"; note config-delete boot-args
  fi
  log "config: boot-args = $new"
}

# ---------- card ----------
card_kind() {
  if [ -n "${N48_CARD:-}" ]; then echo "$N48_CARD"; return; fi
  ids=$(ioreg -r -c IOPCIDevice -d 1 -l 2>/dev/null | awk '/"vendor-id" = <02100000>/ {v=1} v && /"device-id"/ {print; v=0}' | sed -E 's/.*<(..)(..)....>.*/\2\1/')
  for id in $ids; do case $id in 7550|7551) echo navi48; return ;; 7590) echo navi44; return ;; esac; done
  echo none
}

# ---------- the desktop service's manifest (identities of what THIS install put on the disk; startup.py / watcher.py check it) ----------
le32() { xxd -s "$2" -l 4 -p "$1" | sed -E 's/(..)(..)(..)(..)/\4\3\2\1/'; }
macho_uuid() {   # LC_UUID of a thin 64-bit Mach-O, as 8-4-4-4-12 upper case (no developer tools needed)
  [ "$(xxd -l 4 -p "$1")" = cffaedfe ] || { echo ""; return; }
  n=$((0x$(le32 "$1" 16))); off=32; i=0
  while [ $i -lt "$n" ]; do
    cmd=$((0x$(le32 "$1" $off))); size=$((0x$(le32 "$1" $((off + 4)))))
    if [ $cmd -eq 27 ]; then
      xxd -s $((off + 8)) -l 16 -p "$1" | tr 'a-f' 'A-F' | sed -E 's/(.{8})(.{4})(.{4})(.{4})(.{12})/\1-\2-\3-\4-\5/'; return
    fi
    off=$((off + size)); i=$((i + 1))
  done
  echo ""
}
sha_of() { openssl dgst -sha256 "$1" | awk '{print $NF}'; }
gen_desktop_manifest() {   # $1 = the EFI kext dir
  D="$R/usr/local/navi48/desktop"; out="$D/manifest.json"
  build=$(sw_vers -buildVersion)
  drv() {   # bundle id, kext path (on disk here), executable
    v=$($PB -c "Print :CFBundleVersion" "$2/Contents/Info.plist" 2>/dev/null); u=$(macho_uuid "$2/Contents/MacOS/$3")
    [ -n "$v" ] && [ -n "$u" ] || die "cannot read the identity of $2"
    printf '  "%s": ["%s", "%s"]' "$1" "$v" "$u"
  }
  {
    printf '{\n "version": 2,\n "native_only": true,\n "os_build": "%s",\n' "$build"
    printf ' "aux_kext": "/Library/Extensions/Navi48Accel.kext",\n "aux_sha256": "%s",\n' "$(sha_of "$R/Library/Extensions/Navi48Accel.kext/Contents/MacOS/Navi48Accel")"
    printf ' "drivers": {\n'
    drv com.navi48.bringup "$1/Navi48Bringup.kext" Navi48Bringup; printf ',\n'
    drv com.hackintosh.RDNA4FB "$R/Library/Extensions/RDNA4FB.kext" RDNA4FB; printf ',\n'
    drv com.navi48.accelprobe "$R/Library/Extensions/Navi48Accel.kext" Navi48Accel; printf '\n },\n'
    printf ' "helpers": {'; sep=''
    for h in n48nub n48display n48prepare n48activate navi48test; do printf '%s\n  "%s": "%s"' "$sep" "$h" "$(sha_of "$D/$h")"; sep=','; done
    printf '\n },\n "package_files": {'; sep=''
    for f in startup.py watcher.py hdmi_stage.py native_health.py; do printf '%s\n  "%s": "%s"' "$sep" "$f" "$(sha_of "$D/$f")"; sep=','; done
    for f in com.navi48.desktop-startup.plist com.navi48.desktop-watch.plist; do printf ',\n  "%s": "%s"' "$f" "$(sha_of "$R/Library/LaunchDaemons/$f")"; done
    printf '\n },\n "installed_files": {'; sep=''
    for f in /Library/Extensions/Navi48Accel.kext/Contents/Info.plist /Library/Extensions/Navi48Accel.kext/Contents/MacOS/Navi48Accel \
             /Library/Extensions/RDNA4FB.kext/Contents/Info.plist /Library/Extensions/RDNA4FB.kext/Contents/MacOS/RDNA4FB \
             /Library/GPUBundles/Navi48Metal.bundle/Contents/Info.plist /Library/GPUBundles/Navi48Metal.bundle/Contents/_CodeSignature/CodeResources \
             /Library/GPUBundles/Navi48Metal.bundle/Contents/MacOS/Navi48Metal /Library/GPUBundles/Navi48Metal.bundle/Contents/Resources/libvulkan_radeon.dylib \
             /Library/GPUBundles/Navi48Metal.bundle/Contents/Resources/libn48xlate.dylib /usr/local/navi48/pc-translate.py /usr/local/navi48/pc-translate.sh \
             /usr/local/navi48/n48-translate-one /usr/local/navi48/libn48xlate.dylib /usr/local/navi48/spirv-val /usr/local/navi48/n48-translate.sb \
             /Library/LaunchDaemons/com.navi48.translate.plist /usr/local/navi48/desktop/native_counter_reader.py; do
      [ -f "$R$f" ] || continue
      printf '%s\n  "%s": "%s"' "$sep" "$f" "$(sha_of "$R$f")"; sep=','
    done
    printf '\n }\n}\n'
  } > "$out.tmp"
  plutil -lint -s "$out.tmp" >/dev/null 2>&1 || plutil -convert xml1 -o /dev/null "$out.tmp" >/dev/null 2>&1 || die "desktop manifest is not valid JSON"
  mv "$out.tmp" "$out"; chmod 644 "$out"; chown 0:0 "$out" 2>/dev/null || true
  log "desktop service manifest written (macOS $build)"
}
# apps service: its state says "installed" (the old per-machine installer wrote this; the release installer does)
mark_apps_installed() {
  st="$R/Library/Application Support/Navi48/apps-state"; mkdir -p "$st"
  rm -f "$st/disabled.json" "$st/last-revert.json"   # apps8: an install always starts the allow-list service switched on
  printf '{"boot_id": "release-install", "time": "%s"}\n' "$(date '+%Y-%m-%d %H:%M:%S')" > "$st/installed.json"; note file "$R/Library/Application Support/Navi48"
}

# 0.1.92: the user's application lists (allow.txt / exclude.txt of the allow-list service, apps2.py) survive RDNA4 Uninstall -> Install.
# Uninstall copies them to $USER_APPS (next to the signing chain: that folder is never removed); install merges them into the new payload's
# lists: exclude.txt as it was, allow.txt = the user's own names first (those not in the new list), then the new list minus every name the
# user denied (exclude.txt). The copies stay, so a second install finds them too; the next uninstall replaces them.
USER_APPS="$STATE/user-apps"
APPS_DIR="$R/usr/local/navi48/apps"
# rc6y: the choices made in RDNA4 Settings survive RDNA4 Uninstall -> Install (an update). Before that every update put an RX 9060 XT back
# to step 4 (graphics clock capped at 200 MHz, hardware video off: uninstall deletes the step's NVRAM switches and /usr/local/navi48/nb goes)
# and dropped the fan choice of an RX 9070 XT. Uninstall writes them to $USER_SET/settings.txt (next to the application lists); install puts
# them back when the card is the same kind. What is kept: the fan choice (navi48-fan-curve, navi48-fan-zero) on every card; on the
# RX 9060 XT also the step: the guard's flags always-gfxmax / always-gfxcg / always-idlex (and always-idlex.off, the guard's own verdict)
# and the two video switches. The one-boot clock switches are armed from the flags, exactly as RDNA4 Settings arms them.
# The file always mirrors the LAST uninstall (a step 4 card leaves no flags in it), and every line is checked again before it is used.
USER_SET="$STATE/user-settings"
NB_DIR="$R/usr/local/navi48/nb"
nv_get() {   # the value of one NVRAM variable, empty when absent (tests: N48_NVRAM_DIR/<name>)
  if [ -n "${N48_NVRAM_DIR:-}" ]; then [ -f "$N48_NVRAM_DIR/$1" ] && cat "$N48_NVRAM_DIR/$1" || true; return 0; fi
  nvram "$1" 2>/dev/null | cut -f2- || true
}
set_num_ok() { case "$1" in ''|*[!0-9]*) return 1 ;; esac; [ "${#1}" -le 4 ]; }
set_value_ok() {   # $1 kind (nvram / flag), $2 name, $3 value, $4 card
  case "$1:$2" in
    nvram:navi48-fan-curve) case "$3" in ''|*[!0-9:,]*) return 1 ;; esac; [ "${#3}" -le 96 ] ;;
    nvram:navi48-fan-zero) [ "$3" = 0 ] || [ "$3" = 1 ] ;;
    nvram:navi48-gva) [ "$4" = navi44 ] && { [ "$3" = 0 ] || [ "$3" = 1 ]; } ;;
    nvram:navi48-vcnrt) [ "$4" = navi44 ] && set_num_ok "$3" && [ "$3" -le 3 ] ;;
    flag:always-gfxmax|flag:always-gfxcg) [ "$4" = navi44 ] && [ -z "$3" ] ;;
    flag:always-idlex|flag:always-idlex.off) [ "$4" = navi44 ] && set_num_ok "$3" && [ "$3" -ge 1 ] && [ "$3" -le 1023 ] ;;
    flag:no-safari-gpu) [ -z "$3" ] ;;
    *) return 1 ;;
  esac
}
settings_save() {
  card=$(card_kind); [ "$card" != none ] || { log "RDNA4 Settings choices: no supported card found, nothing kept"; return 0; }
  mkdir -p "$USER_SET"; chmod 755 "$USER_SET"; t="$USER_SET/.settings.tmp"
  { echo "# RDNA4 Settings choices at the last uninstall (put back by the next install on the same kind of card)"; printf 'card\t%s\n' "$card"; } > "$t"
  n=0
  for k in navi48-fan-curve navi48-fan-zero navi48-gva navi48-vcnrt; do
    v=$(nv_get "$k" | tr -d ' \t\r\n')
    if set_value_ok nvram "$k" "$v" "$card"; then printf 'nvram\t%s\t%s\n' "$k" "$v" >> "$t"; n=$((n + 1)); fi
  done
  for f in always-gfxmax always-gfxcg always-idlex always-idlex.off no-safari-gpu; do
    [ -f "$NB_DIR/$f" ] && [ ! -L "$NB_DIR/$f" ] || continue
    v=$(head -1 "$NB_DIR/$f" 2>/dev/null | tr -d ' \t\r\n')
    if set_value_ok flag "$f" "$v" "$card"; then printf 'flag\t%s\t%s\n' "$f" "$v" >> "$t"; n=$((n + 1)); fi
  done
  mv -f "$t" "$USER_SET/settings.txt"; chmod 644 "$USER_SET/settings.txt"
  log "RDNA4 Settings choices: $n kept in $USER_SET (put back by the next install)"
  return 0
}
settings_restore() {   # $1 = the card kind of this install
  f="$USER_SET/settings.txt"
  [ -f "$f" ] && [ ! -L "$f" ] || return 0
  was=$(awk -F'\t' '$1=="card" {print $2; exit}' "$f")
  [ "$was" = "$1" ] || { log "RDNA4 Settings choices: kept for another kind of card (${was:-unknown}), not put back"; return 0; }
  n=0; tab=$(printf '\t')
  while IFS="$tab" read -r kind name val; do
    case "$kind" in nvram|flag) ;; *) continue ;; esac
    set_value_ok "$kind" "$name" "$val" "$1" || { log "RDNA4 Settings choices: skipped $kind $name (not a value RDNA4 Settings writes)"; continue; }
    if [ "$kind" = nvram ]; then sys nvram "$name=$val"; note nvram "$name"
    else mkdir -p "$NB_DIR"; printf '%s' "$val" > "$NB_DIR/$name"; [ -z "$val" ] || echo >> "$NB_DIR/$name"; chmod 644 "$NB_DIR/$name"; fi
    n=$((n + 1))
  done < "$f"
  # the one-boot clock switches of the step, armed for the next start as RDNA4 Settings arms them (the guard takes them over after a verified boot)
  if [ "$1" = navi44 ]; then
    [ -f "$NB_DIR/always-gfxmax" ] && { sys nvram navi48-gfxmax=1; note nvram navi48-gfxmax; }
    [ -f "$NB_DIR/always-gfxcg" ] && { sys nvram navi48-gfxcg=1; note nvram navi48-gfxcg; }
    if [ -f "$NB_DIR/always-idlex" ]; then iv=$(head -1 "$NB_DIR/always-idlex" | tr -d ' \t\r\n'); sys nvram "navi48-idlex=$iv"; note nvram navi48-idlex; fi
  fi
  [ "$n" -gt 0 ] && log "RDNA4 Settings choices: $n put back from the previous install (change them in RDNA4 Settings at any time)"
  return 0
}

# rc6c: games switched by RDNA4 Vulkan Games (rdna4-vk-game.sh replace) point at /usr/local/navi48/vulkan; once that is gone they would
# not start. Uninstall puts every user's original .app back from ~/Applications/RDNA4 Vulkan/Original apps (backup) (the tool's own
# "restore": only the game's .app moves; data, saves untouched). Separate copies made with "make" are left; they stop working.
as_user() {   # $1 = numeric user id, rest = a command: run it with that user's rights (tests and fake mode: as the caller, who is not root)
  au_uid=$1; shift
  if [ "$(id -u)" != 0 ]; then "$@"; return $?; fi
  [ "$au_uid" != 0 ] || return 1
  /usr/bin/sudo -n -H -u "#$au_uid" -- "$@"
}
vulkan_games_restore() {
  tool="$R/usr/local/navi48/vulkan/rdna4-vk-game.sh"
  [ -f "$tool" ] || return 0
  for pf in "$R"/Users/*/"Applications/RDNA4 Vulkan/Original apps (backup)"/*.path; do
    [ -f "$pf" ] && [ ! -L "$pf" ] || continue
    # The note and the path in it were written by a user, in that user's folder: the restore runs AS THAT USER, never as root
    # (as root, a note naming another application would have made this uninstall replace that application). A note that root
    # owns is not one the tool wrote; a symbolic link on the way is not followed.
    bk_dir=$(dirname "$pf"); out_root=$(dirname "$bk_dir")
    if [ -L "$bk_dir" ] || [ -L "$out_root" ] || [ -L "$(dirname "$out_root")" ] || [ -L "$(dirname "$(dirname "$out_root")")" ]; then
      log "WARNING: $pf is behind a symbolic link: left alone"; continue
    fi
    owner=$(stat -f %u "$pf")
    if [ "$owner" = 0 ]; then log "WARNING: $pf belongs to root: left alone (put the game back with Steam's Verify integrity of game files)"; continue; fi
    game=$(head -n 1 "$pf")
    case "$game" in /*.app) ;; *) continue ;; esac
    case "$game" in */../*|*/./*) continue ;; esac
    [ -n "$R" ] && case "$game" in "$R"/*) ;; *) game="$R$game" ;; esac   # fake root (tests)
    if [ -f "$game/Contents/Resources/rdna4-vulkan.txt" ]; then
      if as_user "$owner" /usr/bin/env RDNA4_VK_OUT="$out_root" /bin/bash "$tool" restore "$game" >/dev/null 2>&1; then log "Vulkan game put back to its original: $game"
      else log "WARNING: could not put back the original of $game (Steam: Verify integrity of game files brings it back)"; fi
    fi
  done
  for d in "$R"/Users/*/"Applications/RDNA4 Vulkan"/*/.rdna4-vk-source; do
    [ -f "$d" ] && log "note: the separate RDNA4 Vulkan copy in $(dirname "$d") no longer starts without the driver (remove it in Finder)"
  done
  return 0
}

apps_lists_save() {
  for f in allow.txt exclude.txt; do
    [ -f "$APPS_DIR/$f" ] && [ ! -L "$APPS_DIR/$f" ] || continue
    mkdir -p "$USER_APPS"; chmod 755 "$USER_APPS"
    cp "$APPS_DIR/$f" "$USER_APPS/.$f.tmp" && mv -f "$USER_APPS/.$f.tmp" "$USER_APPS/$f" && chmod 644 "$USER_APPS/$f" \
      && log "kept your application list $f in $USER_APPS (merged back by the next install)"
  done
  return 0
}
apps_names() { [ -f "$1" ] && sed -e 's/^[[:space:]]*//' -e 's/[[:space:]]*$//' "$1" | grep -v -e '^#' -e '^$' || true; }   # apps2.py parse_names
apps_lists_merge() {   # $1 the new allow.txt, $2 the user's saved allow.txt, $3 the user's saved exclude.txt (may be missing); prints the merged list
  apps_names "$3" > "$work/apps-excluded"; apps_names "$1" > "$work/apps-shipped"
  apps_names "$2" | awk -v shipped="$work/apps-shipped" 'BEGIN { while ((getline l < shipped) > 0) have[l]=1 }
    !($0 in have) && !($0 in seen) { seen[$0]=1; print }' > "$work/apps-own"
  awk -v own="$work/apps-own" -v ex="$work/apps-excluded" '
    BEGIN { while ((getline l < ex) > 0) denied[l]=1; n=0; while ((getline l < own) > 0) mine[++n]=l }
    function flush() { if (done) return; done=1; if (n) { print "# your own names (kept from the previous install by RDNA4 Uninstall / Install):"; for (i=1; i<=n; i++) print mine[i] } }
    /^[[:space:]]*#/ && !done { print; next }
    { flush(); t=$0; sub(/^[[:space:]]+/, "", t); sub(/[[:space:]]+$/, "", t); if (t != "" && (t in denied)) next; print }
    END { flush() }' "$1"
}
apps_lists_restore() {
  [ -d "$APPS_DIR" ] && [ -d "$USER_APPS" ] || return 0
  if [ -f "$USER_APPS/exclude.txt" ]; then
    cp "$USER_APPS/exclude.txt" "$APPS_DIR/exclude.txt"; chown 0:0 "$APPS_DIR/exclude.txt" 2>/dev/null || true; chmod 644 "$APPS_DIR/exclude.txt"
    log "application list: your exclude.txt restored ($(apps_names "$APPS_DIR/exclude.txt" | wc -l | tr -d ' ') name(s))"
  fi
  if [ -f "$USER_APPS/allow.txt" ]; then
    : > "$APPS_DIR/allow.txt.rdna4-new"; [ -f "$APPS_DIR/allow.txt" ] && cp "$APPS_DIR/allow.txt" "$APPS_DIR/allow.txt.rdna4-new"
    apps_lists_merge "$APPS_DIR/allow.txt.rdna4-new" "$USER_APPS/allow.txt" "$USER_APPS/exclude.txt" > "$APPS_DIR/allow.txt.rdna4-merge"
    rm -f "$APPS_DIR/allow.txt.rdna4-new"; mv -f "$APPS_DIR/allow.txt.rdna4-merge" "$APPS_DIR/allow.txt"
    chown 0:0 "$APPS_DIR/allow.txt" 2>/dev/null || true; chmod 644 "$APPS_DIR/allow.txt"
    log "application list: $(wc -l < "$work/apps-own" | tr -d ' ') of your own name(s) merged back into allow.txt"
  fi
  note user-apps "$USER_APPS"
}

# ---------- install ----------
copy_tree() {   # $1 source, $2 destination (replaced), receipt "file"
  mkdir -p "$(dirname "$2")"
  [ -e "$2" ] && [ ! -e "$2.rdna4-old" ] && mv "$2" "$2.rdna4-old" && note moved-aside "$2"
  rm -rf "$2"; cp -R "$1" "$2"
  chown -R 0:0 "$2" 2>/dev/null || true; chmod -R go-w "$2"
  # rc4f: an unpacker may have given every file owner-only permissions (700 / 600). Root-owned copies of those cannot be
  # read by the user: apps "may be damaged or incomplete", Metal bundles do not load. X = execute only where it already is.
  chmod -R a+rX "$2"
  note file "$2"
}
RECOVERY_NAME="RDNA4: Remove the driver (restore the pre-install config)"   # ASCII only: the OpenCore picker font
verify_payload() {   # $1 release dir: every file listed in SHA256SUMS must match; with the project's public key the list must be signed
  rel=$1
  if [ -f "$HERE/release-key.pub" ]; then
    [ -f "$rel/SHA256SUMS" ] && [ -f "$rel/SHA256SUMS.sig" ] || die "this release is not signed: refusing (official builds always are)"
    openssl dgst -sha256 -verify "$HERE/release-key.pub" -signature "$rel/SHA256SUMS.sig" "$rel/SHA256SUMS" >/dev/null 2>&1 || die "the release signature does not match the project key: refusing"
  elif [ -f "$rel/SHA256SUMS" ]; then log "development build: file list checked, no release signature"
  elif [ "${N48_FAKE:-0}" = 1 ] && [ "${N48_FAKE_REQUIRE_LIST:-0}" != 1 ] || [ "${N48_DEV_NO_LIST:-0}" = 1 ]; then log "development build: no file list"; return 0
  # A release without its file list was installed unchecked ("development build: no file list"). Every published release has one
  # (build-release.sh writes it), so its absence means the folder is incomplete or was altered: refuse. A developer who runs the
  # installer from a source tree sets N48_DEV_NO_LIST=1; the fake-mode tests run without a list unless N48_FAKE_REQUIRE_LIST=1.
  else die "this release has no file list (SHA256SUMS), so its files cannot be checked: refusing. Download the release again"; fi
  ( cd "$rel" && while IFS= read -r line; do
      h=${line%%  *}; f=${line#*  }
      [ "$(openssl dgst -sha256 "$f" 2>/dev/null | awk '{print $NF}')" = "$h" ] || { echo "rdna4: ERROR: $f does not match the release file list" >&2; exit 1; }
    done < SHA256SUMS ) || die "the release files were changed after it was built: refusing"
  # the install copies by pattern (Extensions/*.kext, LaunchDaemons/*.plist, ...): a payload file the list does not name would be
  # installed unchecked, so it is refused too (Finder's .DS_Store aside). Every release up to rc7l lists its whole payload.
  # The three applications are copied by pattern too ("$REL"/apps/*.app), so the apps folder is held to the same rule.
  if [ -d "$rel/payload" ]; then
    extra=$(cd "$rel" && find payload $([ -d apps ] && echo apps) \( -type f -o -type l \) ! -name .DS_Store | awk 'FILENAME == "SHA256SUMS" { listed[substr($0, index($0, "  ") + 2)] = 1; next } !($0 in listed)' SHA256SUMS - | head -5)
    [ -z "$extra" ] || die "the release has files its file list does not name ($(printf '%s' "$extra" | tr '\n' ' ')): refusing"
  fi
  log "release files verified"
}
preconditions() {   # shared by plan and install; touches nothing
  EFI=$1; REL=$2; P="$REL/payload"; CFG="$EFI/EFI/OC/config.plist"
  [ -f "$CFG" ] || die "no OpenCore config.plist in $EFI"
  [ -d "$P" ] || die "release payload missing"
  plutil -lint "$CFG" >/dev/null 2>&1 || die "config.plist is not a valid property list: nothing changed"
  [ -e "$RECEIPT" ] && die "already installed (receipt $RECEIPT): uninstall first"
  # A driver installed by hand (the developer's machine, a manual test setup) is never touched: no receipt, so nothing could undo it.
  [ -e "$R/usr/local/navi48" ] && die "a driver installation not made by this installer exists (/usr/local/navi48): nothing changed"
  [ "$(kext_index Navi48Bringup.kext)" -ge 0 ] && die "config.plist already lists Navi48Bringup.kext (not installed by this installer): nothing changed"
  # OpenCore Vault signs the EFI's files: adding any file would make OpenCore refuse to boot
  v=$(pbq "Print :Misc:Security:Vault" || echo Optional)
  [ "$v" = Optional ] || die "OpenCore Vault is '$v': adding files would stop OpenCore from booting. Set Vault to Optional first: nothing changed"
  card=$(card_kind); [ "$card" != none ] || die "no supported card (RX 9070 / 9070 XT / 9060 XT) found"
  verify_payload "$REL"
  smc_gpu_plan
}
edit_config() {   # every config.plist change; CFG may be a copy (plan)
  ensure_kext Lilu.kext Contents/MacOS/Lilu "" "" first
  ensure_kext AMFIAnchor.kext Contents/MacOS/AMFIAnchor 20.0.0 25.99.99 after:Lilu.kext
  ensure_kext Navi48LocalAnchor.kext "" 20.0.0 25.99.99 after:AMFIAnchor.kext
  ensure_kext Navi48Bringup.kext Contents/MacOS/Navi48Bringup "" "" end
  smc_gpu_config
  # shellcheck disable=SC2046
  bootargs_merge $(grep -v '^#' "$P/defaults/$card.bootargs" | tr '\n' ' ')
  # rc6b (2 Dec 2026): macOS's size of the card's BAR0. ResizeAppleGpuBars 0 gives the card a 256 MiB CPU window: a 9060 XT tester's
  # AV1 / VP9 video sessions then found no CPU-visible memory and every browser decoded in software; 10 (BAR0 at most 1 GiB, the size
  # this driver is tested with) fixed it. A firmware that offers less keeps less; UEFI -> Quirks -> ResizeGpuBars is not touched.
  # Uninstall puts the whole pre-install config back, this value included.
  rb=$(pbq "Print :Booter:Quirks:ResizeAppleGpuBars" || true)
  if [ "$rb" != 10 ]; then
    if [ -n "$rb" ]; then pb "Set :Booter:Quirks:ResizeAppleGpuBars 10" || true
    elif pbq "Print :Booter:Quirks" >/dev/null; then pb "Add :Booter:Quirks:ResizeAppleGpuBars integer 10" || true; fi   # never invents a Booter section
    if [ "$(pbq "Print :Booter:Quirks:ResizeAppleGpuBars" || true)" = 10 ]; then
      note config-rebar-before "${rb:-absent}"; log "config: ResizeAppleGpuBars ${rb:-absent} -> 10"
    else log "config: ResizeAppleGpuBars could not be set (no Booter -> Quirks?): left as it was"; fi
  fi
  if [ -f "$P/EFI-Tools/OpenShell.efi" ]; then   # the boot-picker way back (OpenCore's own shell + our startup.nsh, its own folder)
    pbq "Print :Misc:Tools" >/dev/null || pb "Add :Misc:Tools array"
    n=$(pbq "Print :Misc:Tools" | grep -c "^ *Path = " || true); t=":Misc:Tools:$n"   # "^ *": RealPath = must not count
    pb "Add $t dict"; pb "Add $t:Arguments string"; pb "Add $t:Auxiliary bool false"; pb "Add $t:Comment string RDNA4 driver: restore the OpenCore config of before the install"
    pb "Add $t:Enabled bool true"; pb "Add $t:Flavour string OpenShell:UEFIShell:Shell"; pb "Add $t:FullNvramAccess bool false"
    pb "Add $t:Name string $RECOVERY_NAME"; pb "Add $t:Path string RDNA4/RDNA4Remove.efi"; pb "Add $t:RealPath bool true"; pb "Add $t:TextMode bool false"
    [ "$(pbq "Print $t:Path")" = RDNA4/RDNA4Remove.efi ] || die "config: recovery entry did not stick"
    [ "$(pbq "Print :Misc:Tools" | grep -c "^ *Path = ")" = $((n + 1)) ] || die "config: Tools list has an unexpected entry"
    log "config: boot-picker entry '$RECOVERY_NAME' added"
  fi
}
do_plan() {
  preconditions "$1" "$2"
  work=$(mktemp -d); trap 'rm -rf "$work"' EXIT
  cp -p "$CFG" "$work/config.plist"; CFG="$work/config.plist"; RECEIPT="$work/receipt"; : > "$RECEIPT"
  edit_config > "$work/log" 2>&1 || { cat "$work/log"; die "plan failed"; }
  echo "Card: $card"
  echo "OpenCore config.plist (backed up first):"
  sed -n 's/^rdna4: config: added \(.*\) at .*/  + kext \1/p; s/^rdna4: config: \(.*\) already listed, enabled/  = kext \1 (already there, gets enabled)/p' "$work/log"
  grep -q "boot-picker entry" "$work/log" && echo "  + boot-menu entry: $RECOVERY_NAME"
  sed -n 's/^rdna4: config: ResizeAppleGpuBars \(.*\) -> 10$/  Booter -> Quirks -> ResizeAppleGpuBars: \1 -> 10 (the card gets up to 1 GiB of CPU-visible memory; AV1 \/ VP9 video needs it)/p' "$work/log"
  echo "  boot-args before: $(awk -F'\t' '$1=="config-bootargs-before" {print $2}' "$RECEIPT")"
  echo "  boot-args after:  $(pbq "Print :NVRAM:Add:$GUID:boot-args")"
  grep -q "^config-delete" "$RECEIPT" && echo "  + NVRAM -> Delete: boot-args"
  echo "Files:"
  K="$EFI/EFI/OC/Kexts"
  echo "  EFI/OC/Kexts: Navi48Bringup.kext, Navi48LocalAnchor.kext (this Mac's own signing key)$([ -e "$K/Lilu.kext" ] || echo ", Lilu.kext")$([ -e "$K/AMFIAnchor.kext" ] || echo ", AMFIAnchor.kext")"
  [ -z "$SMC_GPU" ] || echo "  EFI/OC/Kexts/$SMC_GPU (RX 9060 XT temperature sync)"
  [ -z "$SMC_GPU_SKIP" ] || echo "  $SMC_GPU_SKIP"
  for k in "$P"/Extensions/*.kext; do [ -e "$k" ] && echo "  /Library/Extensions/$(basename "$k")"; done
  echo "  /Library/GPUBundles: Navi48Metal.bundle, Navi48VADriver.bundle (signed on this Mac)"
  [ -d "$P/navi48" ] && echo "  /usr/local/navi48 (services)"
  for a in "$P"/LaunchAgents/*.plist; do [ -e "$a" ] && echo "  /Library/LaunchAgents/$(basename "$a")"; done
  [ -d "$P/navi48/apps" ] && { [ -f "$USER_APPS/allow.txt" ] || [ -f "$USER_APPS/exclude.txt" ]; } && echo "  your application lists from the last uninstall (allow.txt / exclude.txt in $USER_APPS) are merged back"
  echo "  /Applications/RDNA4: RDNA4 Settings, RDNA4 Report, RDNA4 Uninstall$([ -d "$REL/apps/RDNA4 Vulkan Games.app" ] && echo ", RDNA4 Vulkan Games")"
  [ -f "$P/navi48/vulkan/libvulkan_radeon.dylib" ] && echo "  /usr/local/navi48/vulkan: RDNA4's own Vulkan driver (RADV) for the Vulkan games you switch in RDNA4 Vulkan Games (only the game's .app is swapped; the original is kept)"
  keys=$(grep -v '^#' "$P/defaults/$card.nvram" 2>/dev/null | cut -d= -f1 | grep '^navi48-' | tr '\n' ' ')
  [ -n "$keys" ] && echo "NVRAM: $keys"
  echo "  Safari's GPU path: Navi48Metal and Navi48VADriver also under $SAFARI_DIR (hard links, no copy; Data volume, the system volume stays sealed), so Safari draws and decodes H.264 / HEVC on the card"
  sysvideo_check "$P"
  if [ -z "$SV_WHY" ]; then
    echo "macOS system volume (optional, because authenticated root is off on this Mac; one new boot snapshot):"
    echo "  + $SYS_AV1 (AV1 hardware decode, signed on this Mac)"
    echo "Not changed: SIP, AMFI (stays on), your other kexts, the other parts of config.plist (except the line above), other files of the system volume."
  else
    echo "macOS system volume: not changed ($SV_WHY). AV1 hardware decode is left out; everything else works."
    echo "Not changed: SIP, AMFI (stays on), your other kexts, the other parts of config.plist (except the lines above)."
  fi
}
# An install that stops half way must not leave OpenCore's config.plist pointing at a driver whose services, NVRAM defaults and
# boot guard are not there yet. Until do_install has written "done ok", leaving the script puts config.plist back from the copy
# made at the start and says so (the dialog shows these lines). Files already copied stay listed in the receipt for RDNA4 Uninstall.
INSTALL_STAGE=; INSTALL_BAK=
efi_kext_put() {   # $1 = kext name: the whole new copy lands beside the old one first, so a copy that fails (EFI full) never leaves a partial kext under the name config.plist lists
  rm -rf "$K/$1.rdna4-new"
  cp -R "$P/EFI-Kexts/$1" "$K/$1.rdna4-new" || { rm -rf "$K/$1.rdna4-new"; die "$1 could not be copied to the EFI partition (is it full?)"; }
  if [ -e "$K/$1" ]; then mv "$K/$1" "$K/$1.rdna4-old-$stamp"; note efi-moved-aside "$K/$1.rdna4-old-$stamp"; fi
  mv "$K/$1.rdna4-new" "$K/$1"; note efi-file "$K/$1"
}
install_guard() {
  rc=$?
  [ -z "${work:-}" ] || rm -rf "$work"
  if [ "$INSTALL_STAGE" = started ]; then
    if [ -f "$INSTALL_BAK" ] && cmp -s "$INSTALL_BAK" "$CFG"; then
      echo "rdna4: the installation did not finish. config.plist was not changed yet." >&2
    elif [ -f "$INSTALL_BAK" ] && cp -p "$INSTALL_BAK" "$CFG.rdna4-restore" && mv -f "$CFG.rdna4-restore" "$CFG"; then
      echo "rdna4: the installation did not finish. config.plist was put back as it was before, so the next start does not load a half-installed driver." >&2
    else
      echo "rdna4: the installation did not finish AND config.plist could not be put back. Before you restart, copy $INSTALL_BAK over $CFG by hand." >&2
    fi
    echo "rdna4: files that were already copied are listed in the receipt: run RDNA4 Uninstall to remove them, then install again." >&2
  fi
  exit "$rc"
}
do_install() {
  preconditions "$1" "$2"
  # SIP guards /Library/GPUBundles (rootless.conf: KernelExtensionManagement). Stop here, before anything is changed.
  mkdir -p "$R/Library/GPUBundles" 2>/dev/null || true
  if ( : > "$R/Library/GPUBundles/.rdna4-probe" ) 2>/dev/null; then rm -f "$R/Library/GPUBundles/.rdna4-probe"
  else die "System Integrity Protection guards /Library/GPUBundles, so the driver cannot be installed yet. In EFI/OC/config.plist set NVRAM -> Add -> $GUID -> csr-active-config to 03000000, add csr-active-config under NVRAM -> Delete -> $GUID, restart and run RDNA4 Install again: nothing changed"; fi
  # The copy of config.plist comes first: without it there is no way back, so nothing else is written (no receipt either) if it fails.
  stamp=$(date +%Y%m%d-%H%M%S)
  cp -p "$CFG" "$CFG.rdna4-backup-$stamp" 2>/dev/null || { rm -f "$CFG.rdna4-backup-$stamp" 2>/dev/null || true; die "config.plist could not be copied to $CFG.rdna4-backup-$stamp (is the EFI partition full or read-only?): nothing changed"; }
  INSTALL_BAK="$CFG.rdna4-backup-$stamp"; INSTALL_STAGE=started; trap install_guard EXIT
  mkdir -p "$STATE"; chmod 755 "$STATE"; : > "$RECEIPT"; chmod 644 "$RECEIPT"
  note date "$(date '+%Y-%m-%d %H:%M:%S')"; note card "$card"; note efi "$EFI"
  efi_device=$(disk_info "$EFI" DeviceIdentifier || true)
  efi_uuid=$(disk_info "$EFI" VolumeUUID || true)
  [ -n "$efi_device" ] && note efi-device "$efi_device"
  [ -n "$efi_uuid" ] && note efi-uuid "$efi_uuid"
  efi_pu=$(disk_info "$EFI" DiskUUID || true); [ -n "$efi_pu" ] && note efi-partuuid "$efi_pu"   # rc7f
  note config-backup "$CFG.rdna4-backup-$stamp"; log "config.plist backed up"
  note config-backup-sha256 "$(sha_of "$CFG.rdna4-backup-$stamp")"
  K="$EFI/EFI/OC/Kexts"
  # 1. EFI kexts: ours always; Lilu / AMFIAnchor only if the EFI has none
  efi_kext_put Navi48Bringup.kext
  if [ -n "$SMC_GPU" ]; then efi_kext_put "$SMC_GPU"; fi
  for k in Lilu.kext AMFIAnchor.kext; do
    if [ ! -e "$K/$k" ]; then
      cp -R "$P/EFI-Kexts/$k" "$K/$k"; note efi-file "$K/$k"; log "added $k (the EFI had none)"
    else
      # an older copy is replaced: Lilu before 1.7.1 turns itself off on macOS 26, and AMFIAnchor needs Lilu 1.7.2
      have=$($PB -c "Print :CFBundleVersion" "$K/$k/Contents/Info.plist" 2>/dev/null || echo 0)
      want=$($PB -c "Print :CFBundleVersion" "$P/EFI-Kexts/$k/Contents/Info.plist" 2>/dev/null || echo 0)
      if [ "$have" != "$want" ] && [ "$(printf '%s\n%s\n' "$have" "$want" | sort -V | head -1)" = "$have" ]; then
        efi_kext_put "$k"; log "replaced $k $have with $want (the EFI's copy was too old)"
      fi
    fi
  done
  # 2. this Mac's own signing chain + anchor kext + signed GPU bundles (AMFI stays on)
  export N48_KEYS="$STATE/Signing" N48_RCODESIGN="$P/tools/rcodesign"
  [ -d "$N48_KEYS" ] || { "$SIGN" init; note signing "$N48_KEYS"; }
  # rc4n: an anchor left in the EFI by an earlier install may carry ANOTHER chain's root (the chain was made again): then the bundles
  # signed now are refused inside WindowServer ("platform binary, but mapped file is not") and the desktop never comes. Rebuild it.
  if [ -e "$K/Navi48LocalAnchor.kext" ]; then
    want=$(openssl x509 -in "$N48_KEYS/root.cert.pem" -noout -subject | awk '{print $NF}' | tr -cd '0-9a-fA-F' | cut -c1-16)
    have=$($PB -c "Print :CFBundleIdentifier" "$K/Navi48LocalAnchor.kext/Contents/Info.plist" 2>/dev/null | sed 's/^com\.navi48\.localanchor\.//')
    if [ -n "$want" ] && [ "$have" != "$want" ]; then
      mv "$K/Navi48LocalAnchor.kext" "$K/Navi48LocalAnchor.kext.rdna4-old-$stamp"; note efi-moved-aside "$K/Navi48LocalAnchor.kext.rdna4-old-$stamp"
      log "the EFI's anchor ($have) did not match this Mac's signing chain ($want): made again"
    fi
  fi
  [ -e "$K/Navi48LocalAnchor.kext" ] || { "$SIGN" anchor "$K/Navi48LocalAnchor.kext"; note efi-file "$K/Navi48LocalAnchor.kext"; }
  work=$(mktemp -d)   # removed by install_guard (the EXIT trap set above)
  gpub_links_undo   # links left behind by an earlier install: the real folders go back first (copy_tree must never follow a link)
  for b in Navi48Metal Navi48VADriver; do
    "$SIGN" sign "$P/GPUBundles/$b.bundle" "$work/$b.bundle"
    copy_tree "$work/$b.bundle" "$R/Library/GPUBundles/$b.bundle"
  done
  # rc4n: what the reference machine has beside the bundles (added by hand there on 20 Nov 2026, now part of the install):
  # Metal 4 (the bundle offers Metal 4 / its GPU family only when these two root-owned marker files exist)
  for m in metal4-on metal4-family; do
    f="$R/Library/GPUBundles/Navi48Metal.$m"; : > "$f"; chown 0:0 "$f" 2>/dev/null || true; chmod 644 "$f"; note file "$f"
  done
  # HEVC hardware encode: VideoToolbox looks for the HEVC encoder in AMDRadeonVADriver2; a link to our video driver answers it.
  # Only when nothing of that name is there (a real AMD driver bundle is never touched).
  V2="$R/Library/GPUBundles/AMDRadeonVADriver2.bundle"
  if [ ! -e "$V2" ]; then
    mkdir -p "$V2/Contents/MacOS"; ln -s /Library/GPUBundles/Navi48VADriver.bundle/Contents/MacOS/Navi48VADriver "$V2/Contents/MacOS/AMDRadeonVADriver2"
    chown -R 0:0 "$V2" 2>/dev/null || true; chmod -R go-w "$V2"; chmod 755 "$V2" "$V2/Contents" "$V2/Contents/MacOS"; note file "$V2"
  fi
  # 3. the boot-picker way back: OpenCore's own shell, in its own folder, runs our startup.nsh (RealPath) on THIS volume only
  if [ -f "$P/EFI-Tools/OpenShell.efi" ]; then
    T="$EFI/EFI/OC/Tools/RDNA4"; mkdir -p "$T"
    cp "$P/EFI-Tools/OpenShell.efi" "$T/RDNA4Remove.efi"; cp "$HERE/rdna4-startup.nsh" "$T/startup.nsh"
    cp -p "$CFG.rdna4-backup-$stamp" "$EFI/EFI/OC/config.plist.rdna4-pre"
    echo "RDNA4 recovery marker: the boot-picker entry restores config.plist.rdna4-pre on this volume" > "$EFI/EFI/OC/rdna4-restore.txt"
    note efi-file "$T"; note efi-file "$EFI/EFI/OC/config.plist.rdna4-pre"; note efi-file "$EFI/EFI/OC/rdna4-restore.txt"
  fi
  # 4. config.plist: order Lilu -> AMFIAnchor -> our anchor; our driver at the end; the boot-picker entry
  edit_config
  plutil -lint "$CFG" >/dev/null || { cp -p "$CFG.rdna4-backup-$stamp" "$CFG"; die "config.plist became invalid: backup restored"; }
  # 5. /Library/Extensions kexts (macOS asks the user once to Allow them), services, NVRAM defaults
  for k in "$P"/Extensions/*.kext; do [ -e "$k" ] && copy_tree "$k" "$R/Library/Extensions/$(basename "$k")"; done
  [ -d "$P/navi48" ] && copy_tree "$P/navi48" "$R/usr/local/navi48"
  # the services' own Python (python-build-standalone, PSF licence): a clean macOS has only Apple's python3 stub
  if [ -d "$P/python" ]; then
    mkdir -p "$R/usr/local/navi48"; rm -rf "$R/usr/local/navi48/python"; cp -R "$P/python" "$R/usr/local/navi48/python"
    chown -R 0:0 "$R/usr/local/navi48/python" 2>/dev/null || true; chmod -R go-w "$R/usr/local/navi48/python"
    chmod -R a+rX "$R/usr/local/navi48/python"
    # rc4d: a release downloaded from the internet carries the quarantine flag, and macOS refuses to run or load a flagged
    # program: clear it BEFORE the self-test (the general clean-up below came too late for this one).
    xattr -dr com.apple.quarantine "$R/usr/local/navi48/python" 2>/dev/null || true
    py="$R/usr/local/navi48/python/bin/python3"
    # rc4e: the package no longer contains symbolic links (some unpackers turn a link into a small text file that holds
    # the link's target: "python3: line 1: python3.12: command not found"). The installer creates the links here.
    while IFS='	' read -r l t; do
      [ -n "$l" ] || continue
      rm -f "$R/usr/local/navi48/python/$l"; ln -s "$t" "$R/usr/local/navi48/python/$l"
    done <<'N48LINKS'
bin/2to3	2to3-3.12
bin/idle3	idle3.12
bin/pydoc3	pydoc3.12
bin/python	python3.12
bin/python3	python3.12
bin/python3-config	python3.12-config
lib/pkgconfig/python3-embed.pc	python-3.12-embed.pc
lib/pkgconfig/python3.pc	python-3.12.pc
share/man/man1/python.1	python3.12.1
share/man/man1/python3.1	python3.12.1
N48LINKS
    chmod +x "$R/usr/local/navi48/python/bin/python3.12" 2>/dev/null || true
    perr=$("$py" -I -c 'import sqlite3, ctypes, plistlib, hashlib, json' 2>&1) || die "the bundled Python does not run on this Mac: $(printf '%s' "$perr" | tail -3 | tr '\n' ' ' | cut -c1-400)"
    log "services' Python installed ($("$R/usr/local/navi48/python/bin/python3" -I -c 'import sys; print(sys.version.split()[0])'))"
  fi
  # a release downloaded from the internet carries the quarantine flag: launchd would refuse to start those programs
  for d in "$R/usr/local/navi48" "$R/Library/GPUBundles/Navi48Metal.bundle" "$R/Library/GPUBundles/Navi48VADriver.bundle" "$R/Applications/RDNA4"; do
    [ -e "$d" ] && xattr -dr com.apple.quarantine "$d" 2>/dev/null || true
  done
  for d in "$P"/LaunchDaemons/*.plist; do [ -e "$d" ] || continue; mkdir -p "$R/Library/LaunchDaemons"; cp "$d" "$R/Library/LaunchDaemons/"; chmod 644 "$R/Library/LaunchDaemons/$(basename "$d")"; note file "$R/Library/LaunchDaemons/$(basename "$d")"; done
  # rc7n: agents that run in the user's session (com.navi48.vrrrestore: puts a second display back on its Variable mode after a restart)
  for d in "$P"/LaunchAgents/*.plist; do [ -e "$d" ] || continue; mkdir -p "$R/Library/LaunchAgents"; cp "$d" "$R/Library/LaunchAgents/"; chmod 644 "$R/Library/LaunchAgents/$(basename "$d")"; note file "$R/Library/LaunchAgents/$(basename "$d")"; done
  # rc4j: the driver's log is saved at every start by com.navi48.bootlog (n48-bootlog.sh); the folder goes with an uninstall
  mkdir -p "$R/Library/Logs/RDNA4"; chmod 755 "$R/Library/Logs/RDNA4"; note file "$R/Library/Logs/RDNA4"
  if [ -s "$P/defaults/$card.always" ]; then   # the boot guard's flags: which one-boot switches it re-arms after a verified boot
    mkdir -p "$R/usr/local/navi48/nb"
    grep -v '^#' "$P/defaults/$card.always" | while IFS='=' read -r flag val; do
      case "$flag" in always|always-[a-z0-9]*) printf '%s' "$val" > "$R/usr/local/navi48/nb/$flag"; chmod 644 "$R/usr/local/navi48/nb/$flag" ;; ?*) log "skipped unknown guard flag $flag" ;; esac
    done
  fi
  if [ -f "$P/defaults/$card.nvram" ]; then
    grep -v '^#' "$P/defaults/$card.nvram" | while IFS='=' read -r key val; do
      [ -n "$key" ] || continue
      case "$key" in navi48-*) sys nvram "$key=$val"; note nvram "$key" ;; *) log "skipped non-driver NVRAM key $key" ;; esac
    done
  fi
  [ -d "$R/usr/local/navi48/desktop" ] && gen_desktop_manifest "$K"
  [ -d "$R/usr/local/navi48/apps" ] && mark_apps_installed
  apps_lists_restore
  settings_restore "$card"   # rc6y: after the card's defaults, so the user's own choice wins
  # the small apps (RDNA4 Settings / Report / Uninstall) + a copy of these tools, so uninstall works even if the download is deleted
  for a in "$REL"/apps/*.app; do [ -e "$a" ] && copy_tree "$a" "$R/Applications/RDNA4/$(basename "$a")"; done
  [ -d "$R/Applications/RDNA4" ] && xattr -dr com.apple.quarantine "$R/Applications/RDNA4" 2>/dev/null || true
  for k in "$P"/Extensions/*.kext; do [ -e "$k" ] && sys kmutil load -p "$R/Library/Extensions/$(basename "$k")" >/dev/null 2>&1 || true; done
  # 6. optional: the system-volume copies (AV1 decoder, Safari's GPU process). Its own process, so that a refusal there (it leaves the
  # system volume as it was) never stops or undoes the rest of the install.
  sysvideo_check "$P"
  if [ -n "$SV_WHY" ]; then log "system volume: not changed ($SV_WHY); AV1 hardware decode is left out"
  elif ! N48_PAYLOAD_VERIFIED=1 /bin/sh "$HERE/n48-install-root.sh" system-video "$REL"; then
    log "system volume: step refused (see above); the system volume was left as it was, everything else is installed"
  fi
  # 7. Safari's GPU path (rc7l): at once; never stops the install (Safari then draws in software, the guard tries again at every start)
  safari_gpu install || log "Safari GPU path: not made now (see above); Safari draws in software until it is"
  note done ok
  INSTALL_STAGE=done
  log "installed for $card; restart to start the driver"
}

# ---------- update (rc7f, 5 Dec 2026) ----------
# RDNA4 Install on a Mac where this installer already put the driver: the new release's files replace the installed ones in place, so
# an update is one run and one restart (before: RDNA4 Uninstall, restart, RDNA4 Install, restart). Only what differs is replaced.
# Kept as they are: the pre-install config backup (RDNA4 Uninstall still restores exactly that one), the signing chain and the anchor kext,
# Lilu and AMFIAnchor (never touched by an update), the user's application lists, the RDNA4 Settings choices, the boot guard's state
# (nb/: its flags are written again from the card's defaults, then the user's choices on top, as an install does), and every NVRAM
# switch that already has a value (only missing ones are set). Every replaced file is first copied to $STATE/update-backup/<date>/ on
# the Mac's own disk (never on the EFI, which is small); the two newest backups are kept. config.plist is written only when the new
# release needs another kext entry or other driver boot-args, after a copy in the same backup folder.
#   update-plan <efi> <release-dir>   what an update would change, in plain words; changes nothing (the GUI shows it before asking)
#   update <efi> <release-dir>        the update itself, on the EFI the user chose (the GUI offers the one with the running kext first)
#   installed                   "installed <Metal version>" when this installer's driver is on the Mac, else "not-installed" (no root)
UPD_SUM="$STATE/installed-payload.txt"   # <part>\t<sha256 over the payload tree>: the GPU bundles are signed on the way in, so their
                                         # installed bytes never equal the payload's; this file says which payload they came from
tree_sha() {   # $1 folder: one sha256 over every regular file's relative path + content
  ( cd "$1" 2>/dev/null && find . -type f | LC_ALL=C sort | while IFS= read -r f; do printf '%s  %s\n' "$(sha_of "$f")" "$f"; done ) \
    | openssl dgst -sha256 | awk '{print $NF}'
}
same_files() {   # $1 source tree, $2 installed tree: 0 when every regular file of $1 is in $2 with the same bytes (extra files in $2 ignored)
  [ -e "$2" ] || return 1
  d=$( cd "$1" && find . -type f | while IFS= read -r f; do cmp -s "$1/$f" "$2/$f" || { echo differs; break; }; done )
  [ -z "$d" ]
}
bundle_ver() { $PB -c "Print :CFBundleVersion" "$1/Contents/Info.plist" 2>/dev/null || echo "none"; }
stamp_get() { [ -f "$UPD_SUM" ] && awk -F'\t' -v k="$1" '$1==k {print $2; exit}' "$UPD_SUM" || true; }
gpub_installed() { if [ -L "$1" ]; then gpub_real "$1"; else echo "$1"; fi; }   # the real folder of a GPU bundle (the boot guard may have linked it)
part_changed() {   # $1 part name, $2 payload bundle, $3 installed bundle: by the recorded payload sum, else (older installs) by version
  have=$(stamp_get "$1")
  if [ -n "$have" ]; then [ "$have" != "$(tree_sha "$2")" ]; return; fi
  [ "$(bundle_ver "$2")" != "$(bundle_ver "$3")" ]
}
loaded_bringup_uuid() {   # the LC_UUID of the Navi48Bringup that macOS runs now (fake: N48_LOADED_UUID)
  if [ "${N48_FAKE:-0}" = 1 ]; then echo "${N48_LOADED_UUID:-}"; return; fi
  kmutil showloaded 2>/dev/null | awk '/ com\.navi48\.bringup \(/ {for (i=1;i<=NF;i++) if ($i ~ /^[0-9A-F]{8}-[0-9A-F]{4}-[0-9A-F]{4}-[0-9A-F]{4}-[0-9A-F]{12}$/) {print $i; exit}}'
}
kext_uuid() { if [ "${N48_FAKE:-0}" = 1 ]; then head -1 "$1" 2>/dev/null; else macho_uuid "$1" 2>/dev/null; fi; }   # fake: the stub's text
driver_efis() {   # the OpenCore EFIs whose Navi48Bringup is the kext macOS runs now (one line each: <device>\t<mount>)
  lu=$(loaded_bringup_uuid); [ -n "$lu" ] || return 0
  find_efi | while IFS='	' read -r dev mount; do
    k="$mount/EFI/OC/Kexts/Navi48Bringup.kext/Contents/MacOS/Navi48Bringup"
    if [ -f "$k" ] && [ "$(kext_uuid "$k")" = "$lu" ]; then printf '%s\t%s\n' "$dev" "$mount"; fi
  done
  return 0
}
upd_use_efi() {   # $1 the EFI the user chose (like install): sets EFI, CFG, BAK, backup_name, UPD_NOBAK, UPD_EFIWARN
  # The user picks the EFI as for an install; the GUI puts the one with the running driver kext first. Not taken from the receipt's
  # mount point / disk number / FAT volume UUID: on 5 Dec 2026 a Mac with three cloned EFIs (one volume UUID) had the receipt's
  # disk1s1 and /Volumes/EFI pointing at two OTHER EFIs after restarts.
  EFI=$1; CFG="$EFI/EFI/OC/config.plist"
  [ -f "$CFG" ] || die "no OpenCore config.plist in $EFI: nothing changed"
  [ -e "$EFI/EFI/OC/Kexts/Navi48Bringup.kext" ] || die "$EFI holds no Navi48Bringup.kext, so the driver is not installed there: choose the EFI you start from"
  backup_name=$(receipt_value config-backup); backup_name=${backup_name##*/}; BAK="$EFI/EFI/OC/$backup_name"; UPD_NOBAK=
  if [ -z "$backup_name" ] || [ ! -f "$BAK" ]; then   # only RDNA4 Uninstall needs it (someone cleaned the EFI by hand): the update goes on
    UPD_NOBAK=1; log "WARNING: the pre-install config backup (${backup_name:-none}) is not on $EFI: the update goes on, but RDNA4 Uninstall cannot restore config.plist from it"
  fi
  UPD_EFIWARN=; lu=$(loaded_bringup_uuid)
  if [ -n "$lu" ] && [ "$(kext_uuid "$EFI/EFI/OC/Kexts/Navi48Bringup.kext/Contents/MacOS/Navi48Bringup")" != "$lu" ]; then
    UPD_EFIWARN="WARNING: the driver kext on $EFI is NOT the one this Mac started with. If you start from another EFI, cancel and choose that one."
    log "$UPD_EFIWARN"
  fi
}
upd_preconditions() {   # $1 EFI mount (chosen by the user), $2 release dir; touches nothing
  REL=$2; P="$REL/payload"
  [ -f "$RECEIPT" ] || die "the driver was not installed by this installer (no receipt): use install"
  awk -F'\t' '$1=="done" && $2=="ok" {f=1} END {exit !f}' "$RECEIPT" || die "the last install did not finish (the receipt has no 'done ok'): run RDNA4 Uninstall, then RDNA4 Install"
  [ -d "$P" ] || die "release payload missing"
  card=$(card_kind); [ "$card" != none ] || die "no supported card (RX 9070 / 9070 XT / 9060 XT) found"
  was=$(receipt_value card)
  [ -z "$was" ] || [ "$was" = "$card" ] || die "the driver was installed for $was and this Mac now has $card: run RDNA4 Uninstall, then RDNA4 Install"
  work=$(mktemp -d); trap 'rm -rf "$work"' EXIT
  upd_use_efi "$1"
  plutil -lint "$CFG" >/dev/null 2>&1 || die "config.plist is not a valid property list: nothing changed"
  v=$(pbq "Print :Misc:Security:Vault" || echo Optional)
  [ "$v" = Optional ] || die "OpenCore Vault is '$v': changing files would stop OpenCore from booting. Set Vault to Optional first: nothing changed"
  [ -e "$EFI/EFI/OC/Kexts/Navi48Bringup.kext" ] || die "Navi48Bringup.kext is missing from $EFI/EFI/OC/Kexts: run RDNA4 Uninstall, then RDNA4 Install"
  verify_payload "$REL"
  smc_gpu_plan
}
upd_config_copy() {   # the config.plist this release wants, in $work/config.plist; UPD_CFG=1 when it differs from the live one
  cp -p "$CFG" "$work/config.plist"
  for k in Lilu.kext AMFIAnchor.kext Navi48LocalAnchor.kext; do [ "$(kext_index "$k")" -ge 0 ] || die "config: $k is not listed any more: run RDNA4 Uninstall, then RDNA4 Install"; done
  live=$CFG; keep_receipt=$RECEIPT; CFG="$work/config.plist"; RECEIPT="$work/receipt-config"; : > "$RECEIPT"
  {
    ensure_kext Navi48Bringup.kext Contents/MacOS/Navi48Bringup "" "" end
    smc_gpu_config
    # shellcheck disable=SC2046
    bootargs_merge $(grep -v '^#' "$P/defaults/$card.bootargs" | tr '\n' ' ')
  } > "$work/config.log" 2>&1 || { CFG=$live; RECEIPT=$keep_receipt; cat "$work/config.log" >&2; die "config check failed: nothing changed"; }
  CFG=$live; RECEIPT=$keep_receipt
  plutil -convert xml1 -o "$work/config.live.xml" "$CFG" && plutil -convert xml1 -o "$work/config.new.xml" "$work/config.plist" || die "config.plist could not be read: nothing changed"
  UPD_CFG=; cmp -s "$work/config.live.xml" "$work/config.new.xml" || UPD_CFG=1
  UPD_BA_OLD=$(pbq "Print :NVRAM:Add:$GUID:boot-args" || true)
  UPD_BA_NEW=$($PB -c "Print :NVRAM:Add:$GUID:boot-args" "$work/config.plist" 2>/dev/null || true)
}
upd_scan() {   # sets UPD_* and prints one line per part that changes (nothing printed = nothing to update)
  K="$EFI/EFI/OC/Kexts"
  upd_config_copy
  if [ -n "$UPD_CFG" ]; then
    echo "  OpenCore config.plist (a copy is kept first):"
    [ "$UPD_BA_OLD" = "$UPD_BA_NEW" ] || { echo "    boot-args before: $UPD_BA_OLD"; echo "    boot-args after:  $UPD_BA_NEW"; }
    sed -n 's/^rdna4: config: added \(.*\) at .*/    + kext \1/p; s/^rdna4: config: \(.*\) already listed, enabled/    = kext \1 (enabled again)/p' "$work/config.log" | grep -v "= kext Navi48Bringup.kext" || true
  fi
  UPD_EFI=; same_files "$P/EFI-Kexts/Navi48Bringup.kext" "$K/Navi48Bringup.kext" || { UPD_EFI=1; echo "  EFI/OC/Kexts/Navi48Bringup.kext: $(bundle_ver "$K/Navi48Bringup.kext") -> $(bundle_ver "$P/EFI-Kexts/Navi48Bringup.kext")"; }
  UPD_SMC=
  if [ -n "$SMC_GPU" ] && ! same_files "$P/EFI-Kexts/$SMC_GPU" "$K/$SMC_GPU"; then
    UPD_SMC=1
    smc_version=none
    if [ -f "$K/$SMC_GPU/Contents/Info.plist" ]; then smc_version=$(bundle_ver "$K/$SMC_GPU"); fi
    echo "  EFI/OC/Kexts/$SMC_GPU: $smc_version -> $(bundle_ver "$P/EFI-Kexts/$SMC_GPU") (RX 9060 XT temperature sync)"
  fi
  UPD_KX=
  for k in "$P"/Extensions/*.kext; do
    [ -e "$k" ] || continue; b=$(basename "$k")
    same_files "$k" "$R/Library/Extensions/$b" || { UPD_KX="$UPD_KX $b"; echo "  /Library/Extensions/$b: $(bundle_ver "$R/Library/Extensions/$b") -> $(bundle_ver "$k") (macOS may ask once more to Allow it)"; }
  done
  UPD_GPU=
  for b in Navi48Metal Navi48VADriver; do
    i=$(gpub_installed "$R/Library/GPUBundles/$b.bundle")
    part_changed "$b" "$P/GPUBundles/$b.bundle" "$i" && { UPD_GPU="$UPD_GPU $b"; echo "  /Library/GPUBundles/$b.bundle: $(bundle_ver "$i") -> $(bundle_ver "$P/GPUBundles/$b.bundle") (signed on this Mac)"; }
  done
  UPD_AV1=
  if [ -d "$P/VideoPlugIns/Navi48AV1Decoder.bundle" ] && awk -F'\t' -v p="$SYS_AV1" '$1=="sysvol-file" && $2==p {f=1} END {exit !f}' "$RECEIPT"; then
    part_changed Navi48AV1Decoder "$P/VideoPlugIns/Navi48AV1Decoder.bundle" "${N48_SYSVOL:-}$SYS_AV1" && { UPD_AV1=1; echo "  AV1 decoder: $(bundle_ver "${N48_SYSVOL:-}$SYS_AV1") -> $(bundle_ver "$P/VideoPlugIns/Navi48AV1Decoder.bundle")"; }
  fi
  UPD_NAVI=0
  if [ -d "$P/navi48" ]; then
    # the allow-list service's two lists are the user's (merged on every update, below): they never count as a change
    ( cd "$P/navi48" && find . -type f ) | grep -v -x -e './apps/allow.txt' -e './apps/exclude.txt' > "$work/navi48-files" || true
    while IFS= read -r f; do cmp -s "$P/navi48/$f" "$R/usr/local/navi48/$f" || echo "$f"; done < "$work/navi48-files" > "$work/navi48-changed"
    UPD_NAVI=$(wc -l < "$work/navi48-changed" | tr -d ' ')
    [ "$UPD_NAVI" -eq 0 ] || echo "  /usr/local/navi48 (services): $UPD_NAVI file(s)"
  fi
  UPD_PY=; [ -d "$P/python" ] && ! same_files "$P/python" "$R/usr/local/navi48/python" && { UPD_PY=1; echo "  /usr/local/navi48/python (the services' Python)"; }
  UPD_LD=
  for d in "$P"/LaunchDaemons/*.plist; do [ -e "$d" ] || continue; b=$(basename "$d"); cmp -s "$d" "$R/Library/LaunchDaemons/$b" || { UPD_LD="$UPD_LD $b"; echo "  /Library/LaunchDaemons/$b"; }; done
  UPD_LA=
  for d in "$P"/LaunchAgents/*.plist; do [ -e "$d" ] || continue; b=$(basename "$d"); cmp -s "$d" "$R/Library/LaunchAgents/$b" || { UPD_LA="$UPD_LA $b"; echo "  /Library/LaunchAgents/$b"; }; done
  UPD_APPS=0; : > "$work/apps-changed"
  for a in "$REL"/apps/*.app; do [ -e "$a" ] || continue; b=$(basename "$a"); same_files "$a" "$R/Applications/RDNA4/$b" || { echo "$b" >> "$work/apps-changed"; echo "  /Applications/RDNA4/$b"; }; done
  UPD_APPS=$(wc -l < "$work/apps-changed" | tr -d ' ')
  if [ -f "$P/defaults/$card.nvram" ]; then
    grep -v '^#' "$P/defaults/$card.nvram" | while IFS='=' read -r key val; do
      case "$key" in navi48-*) [ -n "$(nv_get "$key")" ] || echo "  NVRAM: $key=$val (not set yet)" ;; esac
    done
  fi
}
upd_versions() {   # $1 = what to print before; installed -> release, for the parts people know by number
  m=$(bundle_ver "$(gpub_installed "$R/Library/GPUBundles/Navi48Metal.bundle")"); k=$(bundle_ver "$EFI/EFI/OC/Kexts/Navi48Bringup.kext")
  echo "$1 kernel $k, Metal $m -> kernel $(bundle_ver "$P/EFI-Kexts/Navi48Bringup.kext"), Metal $(bundle_ver "$P/GPUBundles/Navi48Metal.bundle")"
}
do_update_plan() {
  upd_preconditions "$1" "$2" > /dev/null   # its log lines (EFI found, files verified) are not part of the plan; errors still show
  [ -z "$UPD_EFIWARN" ] || { echo "$UPD_EFIWARN"; echo; }
  upd_versions "Card: $card. EFI: $EFI. Update:"
  [ -z "$SMC_GPU_SKIP" ] || echo "$SMC_GPU_SKIP"
  upd_scan > "$work/scan"
  if [ -s "$work/scan" ]; then echo "Changes:"; cat "$work/scan"
    echo "Kept: your OpenCore backup from the first install (RDNA4 Uninstall still restores it), the signing key, Lilu, AMFIAnchor, RDNA4 Settings choices, application lists."
    echo "Every replaced file is copied to $STATE/update-backup first. Restart once after the update."
    [ -z "$UPD_NOBAK" ] || echo "Note: the OpenCore backup of the first install ($backup_name) is no longer on the EFI. The update does not need it; RDNA4 Uninstall does."
  else echo "Nothing to update: this release is installed already."; fi
}
upd_put() {   # $1 new tree, $2 installed path, $3 backup name: copy aside, replace; on a failed copy the old one goes back
  if [ -e "$2" ]; then mkdir -p "$(dirname "$B/$3")"; cp -Rp "$2" "$B/$3" || die "could not back up $2 (disk full?): stopped before changing it"; fi
  rm -rf "$2"; mkdir -p "$(dirname "$2")"
  if ! cp -R "$1" "$2"; then rm -rf "$2"; [ -e "$B/$3" ] && cp -Rp "$B/$3" "$2"; die "could not copy the new $2 (disk full?): the old one was put back"; fi
}
do_update() {
  upd_preconditions "$1" "$2"
  # SIP guards /Library/GPUBundles: stop before anything is changed (same probe as install)
  if ( : > "$R/Library/GPUBundles/.rdna4-probe" ) 2>/dev/null; then rm -f "$R/Library/GPUBundles/.rdna4-probe"
  else die "System Integrity Protection guards /Library/GPUBundles now, so the driver cannot be updated: nothing changed"; fi
  upd_versions "rdna4: update for $card:"
  upd_scan > "$work/scan"
  if [ ! -s "$work/scan" ]; then log "nothing to update: this release is installed already"; return 0; fi
  sed 's/^  /rdna4: will change: /' "$work/scan"
  stamp=$(date +%Y%m%d-%H%M%S); B="$STATE/update-backup/$stamp"; mkdir -p "$B"; chmod 700 "$STATE/update-backup" "$B"
  # Copy the optional plugin before enabling its entry. A retry can finish
  # publishing the config even if the first attempt ran out of EFI space.
  if [ -n "$UPD_SMC" ]; then
    note_once efi-file "$SMC_GPU_FILE"
    upd_put "$P/EFI-Kexts/$SMC_GPU" "$K/$SMC_GPU" "efi/$SMC_GPU"
    log "installed $K/$SMC_GPU"
  fi
  # 1. config.plist (only when the release needs another entry or other driver boot-args)
  if [ -n "$UPD_CFG" ]; then
    cp -p "$CFG" "$B/config.plist"
    plutil -lint "$work/config.plist" >/dev/null || die "the new config.plist would be invalid: nothing changed"
    cp -p "$work/config.plist" "$CFG.rdna4-updating" && mv -f "$CFG.rdna4-updating" "$CFG" || die "could not write config.plist: nothing changed"
    plutil -lint "$CFG" >/dev/null || { cp -p "$B/config.plist" "$CFG"; die "config.plist became invalid: the copy was put back"; }
    log "config.plist updated (copy: $B/config.plist)"
  fi
  # 2. the EFI kext
  if [ -n "$UPD_EFI" ]; then upd_put "$P/EFI-Kexts/Navi48Bringup.kext" "$K/Navi48Bringup.kext" efi/Navi48Bringup.kext; log "replaced $K/Navi48Bringup.kext"; fi
  # 3. the GPU bundles: the boot guard's links go first (copies are made only into real folders); the system step makes them again
  if [ -n "$UPD_GPU" ]; then
    export N48_KEYS="$STATE/Signing" N48_RCODESIGN="$P/tools/rcodesign"
    [ -d "$N48_KEYS" ] || die "this Mac's signing chain ($N48_KEYS) is missing: run RDNA4 Uninstall, then RDNA4 Install"
    for b in $UPD_GPU; do "$SIGN" sign "$P/GPUBundles/$b.bundle" "$work/$b.bundle" >/dev/null || die "$b could not be signed: nothing of it changed"; done
    gpub_links_undo
    for b in $UPD_GPU; do
      g="$R/Library/GPUBundles/$b.bundle"; upd_put "$work/$b.bundle" "$g" "GPUBundles/$b.bundle"
      chown -R 0:0 "$g" 2>/dev/null || true; chmod -R go-w "$g"; chmod -R a+rX "$g"; xattr -dr com.apple.quarantine "$g" 2>/dev/null || true
      note_once file "$g"; log "replaced $g"
    done
  fi
  # 4. /Library/Extensions
  for b in $UPD_KX; do
    x="$R/Library/Extensions/$b"; upd_put "$P/Extensions/$b" "$x" "Extensions/$b"
    chown -R 0:0 "$x" 2>/dev/null || true; chmod -R go-w "$x"; chmod -R a+rX "$x"; note_once file "$x"; log "replaced $x"
  done
  # 5. the services: file by file, so the guard's state in nb/ stays; the user's lists and choices are saved first and put back after
  apps_lists_save; settings_save
  for f in allow.txt exclude.txt; do   # the new release's lists; apps_lists_restore merges the user's names back in below
    [ -f "$P/navi48/apps/$f" ] && [ -d "$APPS_DIR" ] && { cp "$P/navi48/apps/$f" "$APPS_DIR/$f"; chown 0:0 "$APPS_DIR/$f" 2>/dev/null || true; chmod 644 "$APPS_DIR/$f"; }
  done
  if [ "$UPD_NAVI" -gt 0 ]; then
    while IFS= read -r f; do
      d="$R/usr/local/navi48/$f"
      if [ -e "$d" ]; then mkdir -p "$(dirname "$B/navi48/$f")"; cp -p "$d" "$B/navi48/$f"; fi
      mkdir -p "$(dirname "$d")"; cp "$P/navi48/$f" "$d.rdna4-new" && mv -f "$d.rdna4-new" "$d" || die "could not copy $d"
      chown 0:0 "$d" 2>/dev/null || true; chmod go-w "$d"; chmod a+rX "$d"
    done < "$work/navi48-changed"
    find "$R/usr/local/navi48" -path "$R/usr/local/navi48/python" -prune -o -type d -name __pycache__ -prune -exec rm -rf {} + 2>/dev/null || true
    xattr -dr com.apple.quarantine "$R/usr/local/navi48" 2>/dev/null || true
    log "services: $UPD_NAVI file(s) replaced"
  fi
  if [ -n "$UPD_PY" ]; then
    py="$R/usr/local/navi48/python"; rm -rf "$py.rdna4-prev"; [ -d "$py" ] && mv "$py" "$py.rdna4-prev"
    cp -R "$P/python" "$py" || { rm -rf "$py"; mv "$py.rdna4-prev" "$py"; die "could not copy the services' Python: the old one was put back"; }
    chown -R 0:0 "$py" 2>/dev/null || true; chmod -R go-w "$py"; chmod -R a+rX "$py"; xattr -dr com.apple.quarantine "$py" 2>/dev/null || true
    for l in bin/2to3:2to3-3.12 bin/idle3:idle3.12 bin/pydoc3:pydoc3.12 bin/python:python3.12 bin/python3:python3.12 bin/python3-config:python3.12-config \
             lib/pkgconfig/python3-embed.pc:python-3.12-embed.pc lib/pkgconfig/python3.pc:python-3.12.pc share/man/man1/python.1:python3.12.1 share/man/man1/python3.1:python3.12.1; do
      rm -f "$py/${l%%:*}"; ln -s "${l#*:}" "$py/${l%%:*}"
    done
    chmod +x "$py/bin/python3.12" 2>/dev/null || true
    if ! "$py/bin/python3" -I -c 'import sqlite3, ctypes, plistlib, hashlib, json' >/dev/null 2>&1; then
      rm -rf "$py"; mv "$py.rdna4-prev" "$py"; die "the new bundled Python does not run on this Mac: the old one was put back"
    fi
    rm -rf "$py.rdna4-prev"; log "services' Python replaced"
  fi
  # 6. the card's defaults: guard flags written again, then the user's choices on top; NVRAM switches only where none is set
  if [ -s "$P/defaults/$card.always" ]; then
    mkdir -p "$NB_DIR"
    grep -v '^#' "$P/defaults/$card.always" | while IFS='=' read -r flag val; do
      case "$flag" in always|always-[a-z0-9]*) printf '%s' "$val" > "$NB_DIR/$flag"; chmod 644 "$NB_DIR/$flag" ;; ?*) log "skipped unknown guard flag $flag" ;; esac
    done
  fi
  if [ -f "$P/defaults/$card.nvram" ]; then
    grep -v '^#' "$P/defaults/$card.nvram" | while IFS='=' read -r key val; do
      case "$key" in navi48-*) if [ -z "$(nv_get "$key")" ]; then sys nvram "$key=$val"; note_once nvram "$key"; log "NVRAM: $key=$val (was not set)"; fi ;; esac
    done
  fi
  settings_restore "$card"
  apps_lists_restore
  # 7. launch daemons and the small apps
  for b in $UPD_LD; do cp "$P/LaunchDaemons/$b" "$R/Library/LaunchDaemons/$b"; chmod 644 "$R/Library/LaunchDaemons/$b"; note_once file "$R/Library/LaunchDaemons/$b"; log "replaced /Library/LaunchDaemons/$b"; done
  for b in $UPD_LA; do mkdir -p "$R/Library/LaunchAgents"; cp "$P/LaunchAgents/$b" "$R/Library/LaunchAgents/$b"; chmod 644 "$R/Library/LaunchAgents/$b"; note_once file "$R/Library/LaunchAgents/$b"; log "replaced /Library/LaunchAgents/$b"; done
  while IFS= read -r b; do
    [ -n "$b" ] || continue; a="$R/Applications/RDNA4/$b"; upd_put "$REL/apps/$b" "$a" "apps/$b"
    chown -R 0:0 "$a" 2>/dev/null || true; chmod -R go-w "$a"; chmod -R a+rX "$a"; xattr -dr com.apple.quarantine "$a" 2>/dev/null || true
    note_once file "$a"; log "replaced $a"
  done < "$work/apps-changed"
  [ -d "$R/usr/local/navi48/desktop" ] && gen_desktop_manifest "$K"
  # 8. the system-volume AV1 decoder again when it changed (its own process: a refusal there leaves the system volume as it was)
  if [ -n "$UPD_AV1" ]; then
    sysvideo_check "$P"
    if [ -n "$SV_WHY" ]; then log "system volume: not changed ($SV_WHY)"
    elif ! N48_PAYLOAD_VERIFIED=1 /bin/sh "$HERE/n48-install-root.sh" system-video "$REL"; then
      log "system volume: step refused (see above); the system volume was left as it was, everything else is updated"
    fi
  fi
  #    Safari's GPU path again (the bundles may be new: their second names are made anew; an older system-copy link moves to it)
  safari_gpu update || log "Safari GPU path: not made now (see above); Safari draws in software until it is"
  # 9. which payload the GPU parts came from; the update itself in the receipt; the two newest backups stay
  { for b in Navi48Metal Navi48VADriver; do [ -d "$P/GPUBundles/$b.bundle" ] && printf '%s\t%s\n' "$b" "$(tree_sha "$P/GPUBundles/$b.bundle")"; done
    [ -d "$P/VideoPlugIns/Navi48AV1Decoder.bundle" ] && printf 'Navi48AV1Decoder\t%s\n' "$(tree_sha "$P/VideoPlugIns/Navi48AV1Decoder.bundle")"; true; } > "$UPD_SUM.tmp"
  mv -f "$UPD_SUM.tmp" "$UPD_SUM"; chmod 644 "$UPD_SUM"
  pu=$(disk_info "$EFI" DiskUUID || true); [ -z "$pu" ] || note_once efi-partuuid "$pu"
  note update "$stamp kernel $(bundle_ver "$K/Navi48Bringup.kext") Metal $(bundle_ver "$R/Library/GPUBundles/Navi48Metal.bundle")"
  ls -1d "$STATE/update-backup"/*/ 2>/dev/null | sort -r | tail -n +3 | while IFS= read -r o; do rm -rf "$o"; done
  log "updated for $card (copies of the replaced files: $B); restart to start the new driver"
}
do_installed() {   # no root needed: the receipt and the bundle's Info.plist are readable by everyone
  if [ -f "$RECEIPT" ] && awk -F'\t' '$1=="done" && $2=="ok" {f=1} END {exit !f}' "$RECEIPT"; then
    echo "installed $(bundle_ver "$(gpub_installed "$R/Library/GPUBundles/Navi48Metal.bundle")")"
  else echo "not-installed"; fi
}

# ---------- Safari's GPU path (rc7l, 6 Dec 2026) ----------
# Safari's GPU process (com.apple.WebKit.GPU) may map code only from a few system places (its sandbox profile), never from
# /Library/GPUBundles, while Metal and the video decode framework find their plug-ins only there. CoreTypes.bundle/Contents/Library is
# a macOS firmlink into the Data volume, and its path (/System/Library/CoreServices/...) is one of those places: the bundles get a second
# name there (hard links: the same files, no copy) and /Library/GPUBundles/<name>.bundle becomes a link to it, the real folder staying
# beside it as .<name>.bundle.real. Works with authenticated root ON (the system volume is not touched), at once (no restart, no
# snapshot). One implementation: nb/gpubundle-links.sh, run here at install / update and by the boot guard at every start (repairs only).
# Reference machine: Safari's GPU process on the card (YouTube ~100 % -> 2.6 % CPU), H.264 / HEVC on the card (~4 % CPU at 4K60).
# Off: nb/no-safari-gpu (RDNA4 Settings / RDNA4 Control); kept across uninstall -> install like the other RDNA4 Settings choices.
SAFARI_DIR="$R/System/Library/CoreServices/CoreTypes.bundle/Contents/Library/RDNA4"
safari_gpu() {   # $1 who (install / update): the guard helper of the installed services, its log lines into ours
  h="$R/usr/local/navi48/nb/gpubundle-links.sh"
  [ -f "$h" ] || { log "Safari GPU path: $h missing, left to the boot guard"; return 0; }
  sl=$(mktemp); N48G_GPUB="$R/Library/GPUBundles" N48G_SYSEXT="$SV_SYSEXT" N48G_DATA="$SAFARI_DIR" N48G_DIR="$R/usr/local/navi48/nb"     N48G_LOG="$sl" N48G_WHO="$1" N48G_CODESIGN="${N48_CODESIGN:-/usr/bin/codesign}" /bin/sh "$h" >/dev/null 2>&1 || true
  sed 's/^[0-9-]* [0-9:]* [a-z]*: /Safari GPU path: /' "$sl" | while IFS= read -r l; do log "$l"; done
  [ -s "$sl" ] || log "Safari GPU path: in order"
  rm -f "$sl"
  note_once safari-gpu "$SAFARI_DIR"; note_once gpubundle-link "$R/Library/GPUBundles/Navi48Metal.bundle"; note_once gpubundle-link "$R/Library/GPUBundles/Navi48VADriver.bundle"
  [ -L "$R/Library/GPUBundles/Navi48Metal.bundle" ] && [ -L "$R/Library/GPUBundles/Navi48VADriver.bundle" ]
}

# ---------- the optional system-volume step ("system video", rc5h, 2 Dec 2026; AV1 only since rc7l) ----------
# Navi48AV1Decoder.bundle (VideoToolbox AV1 decoder) works only from the SYSTEM volume, which stays sealed unless the user turned
# authenticated root off (csrutil, in Recovery): CoreMedia takes plug-ins from /Library/Video/Plug-Ins only when Apple signed them;
# /System/Library/Video/Plug-Ins has no such check. Before rc7l this step also put copies of Navi48Metal and Navi48VADriver into
# /System/Library/Extensions for Safari; Safari's GPU path (above) replaces them. Copies an older install left there are still removed
# by system-video-remove / uninstall (sysvol-file lines in the receipt), and the boot guard moves their links to the second name.
# ONE mount of the live system volume, the copy compared with its source and verified, ONE new snapshot (bless --create-snapshot of
# the live volume, so other root patches stay; never --last-sealed-snapshot). A refusal restores the live volume and makes no snapshot.
SYS_AV1=/System/Library/Video/Plug-Ins/Navi48AV1Decoder.bundle
SYS_METAL=/System/Library/Extensions/Navi48Metal.bundle
SYS_VAD=/System/Library/Extensions/Navi48VADriver.bundle
GPUB_METAL="$R/Library/GPUBundles/Navi48Metal.bundle"
GPUB_VAD="$R/Library/GPUBundles/Navi48VADriver.bundle"
SV_SYSEXT=/System/Library/Extensions   # where pre-rc7l installs put their Safari copies (the guard moves those links to the second name)
[ "${N48_FAKE:-0}" = 1 ] && SV_SYSEXT="${N48_SYSVOL:-/nonexistent}/System/Library/Extensions"
SV_MNT=; SV_TOUCHED=
authroot() {   # disabled | enabled | unknown (csrutil's own answer; reads only)
  if [ "${N48_FAKE:-0}" = 1 ]; then echo "${N48_AUTHROOT:-enabled}"; return; fi
  s=$(csrutil authenticated-root status 2>/dev/null || true)
  case "$s" in *disabled*) echo disabled ;; *enabled*) echo enabled ;; *) echo unknown ;; esac
}
sysvol_device() {   # the APFS volume under the booted system snapshot (/dev/diskNsMsK -> /dev/diskNsM), or nothing
  if [ "${N48_FAKE:-0}" = 1 ]; then echo fake-sysvol; return; fi
  d=$(disk_info / DeviceNode || true)
  case "$d" in /dev/disk[0-9]*s[0-9]*s[0-9]*) ;; *) return 0 ;; esac
  v=${d%s[0-9]*}
  case "$v" in /dev/disk*s*s*|*[!0-9a-z/]*) return 0 ;; esac
  echo "$v"
}
sysvideo_check() {   # $1 payload dir; SV_WHY = why the step is left out (empty: it can run), SV_AV1 = the payload's AV1 decoder or empty
  SV_WHY=; SV_AV1=
  [ -d "$1/VideoPlugIns/Navi48AV1Decoder.bundle" ] && SV_AV1="$1/VideoPlugIns/Navi48AV1Decoder.bundle"
  if [ -z "$SV_AV1" ]; then SV_WHY="this release has no AV1 decoder (payload/VideoPlugIns), nothing to put there"
  elif [ "${N48_SYSTEM_VIDEO:-1}" = 0 ]; then SV_WHY="turned off with N48_SYSTEM_VIDEO=0"
  elif [ "$(authroot)" = enabled ]; then SV_WHY="authenticated root is on, so the system volume stays sealed"
  elif [ "$(authroot)" != disabled ]; then SV_WHY="csrutil does not say that authenticated root is off"
  elif [ -z "$(sysvol_device)" ]; then SV_WHY="macOS does not run from a system snapshot here"
  fi
  return 0
}
code_ok() {   # a bundle whose signature verifies (fake mode: only that it is a bundle)
  [ -f "$1/Contents/Info.plist" ] || return 1
  [ "${N48_FAKE:-0}" = 1 ] && return 0
  codesign --verify --strict "$1" >/dev/null 2>&1
}
sv_ours() { case "$1" in "$SYS_AV1"|"$SYS_METAL"|"$SYS_VAD") return 0 ;; *) return 1 ;; esac; }   # the only system paths this script ever writes
sysvol_mount() {   # $1 device; sets SV_MNT
  if [ "${N48_FAKE:-0}" = 1 ]; then
    [ -n "${N48_SYSVOL:-}" ] && [ -d "$N48_SYSVOL" ] || return 1
    SV_MNT=$N48_SYSVOL; log "(fake) mount -o nobrowse -t apfs $1 $SV_MNT"; return 0
  fi
  m=$(mktemp -d /private/var/tmp/rdna4-sysvol.XXXXXX) || return 1
  if mount -o nobrowse -t apfs "$1" "$m"; then SV_MNT=$m; else rmdir "$m" 2>/dev/null; return 1; fi
}
sysvol_umount() {   # never deletes anything below the mount point: only rmdir, and only after the unmount
  [ -n "$SV_MNT" ] || return 0
  if [ "${N48_FAKE:-0}" != 1 ]; then
    if umount "$SV_MNT" 2>/dev/null || diskutil unmount force "$SV_MNT" >/dev/null 2>&1; then rmdir "$SV_MNT" 2>/dev/null || true
    else log "WARNING: the system volume is still mounted at $SV_MNT (it goes away at the next restart)"; fi
  fi
  SV_MNT=
}
sysvol_sane() {   # the mounted volume is the running macOS's system volume, mounted on its own and writable
  [ -n "$SV_MNT" ] && [ "$SV_MNT" != / ] || return 1
  [ -d "$SV_MNT/System/Library/Extensions" ] && [ -d "$SV_MNT/System/Library/CoreServices" ] || return 1
  v=$($PB -c "Print :ProductVersion" "$SV_MNT/System/Library/CoreServices/SystemVersion.plist" 2>/dev/null || true)
  [ -n "$v" ] && [ "$v" = "$(sw_vers -productVersion)" ] || { log "system volume: it holds macOS '${v:-?}', this Mac runs $(sw_vers -productVersion)"; return 1; }
  if [ "${N48_FAKE:-0}" != 1 ]; then
    [ "$(stat -f %d "$SV_MNT")" != "$(stat -f %d "$(dirname "$SV_MNT")")" ] || return 1   # really mounted there
    [ "$(stat -f %d "$SV_MNT")" != "$(stat -f %d /)" ] || return 1                     # not the running (read-only) snapshot
  fi
  ( : > "$SV_MNT/.rdna4-probe" ) 2>/dev/null || return 1
  rm -f "$SV_MNT/.rdna4-probe"
}
sv_backup() {   # $1 system path: keep what is there now (outside the system volume), then remember the path for sv_restore
  [ -n "$SV_MNT" ] && sv_ours "$1" || return 1
  b="$work/prev$1"
  if [ -e "$SV_MNT$1" ]; then
    mkdir -p "$(dirname "$b")" && cp -R "$SV_MNT$1" "$b.part" && mv "$b.part" "$b" || return 1
  fi
  SV_TOUCHED="$SV_TOUCHED $1"
}
sv_restore() {   # every touched path back to what it held before (a refusal leaves the live system volume as it was)
  [ -n "$SV_MNT" ] || return 0
  ok=1
  for p in $SV_TOUCHED; do
    sv_ours "$p" || continue
    rm -rf "${SV_MNT:?}$p"
    if [ -e "$work/prev$p" ]; then cp -R "$work/prev$p" "$SV_MNT$p" || ok=0; fi
  done
  SV_TOUCHED=
  if [ $ok = 1 ]; then log "system volume: put back as it was"
  else log "WARNING: the system volume could not be put back completely; no new snapshot was made, so the next start still uses the unchanged one"; fi
}
sv_put() {   # $1 source bundle, $2 system path: replace the copy there; it must equal the source byte for byte and verify
  sv_backup "$2" || return 1
  t="${SV_MNT:?}${2:?}"   # never the live system path: the mount must exist
  rm -rf "$t" && cp -R "$1" "$t" || return 1
  chown -R 0:0 "$t" 2>/dev/null || true; chmod -R go-w "$t"; chmod -R a+rX "$t"
  diff -rq "$1" "$t" >/dev/null 2>&1 || { log "system volume: the copy of $(basename "$2") differs from its source"; return 1; }
  code_ok "$t" || { log "system volume: the copy of $(basename "$2") does not verify"; return 1; }
  log "system volume: $2 ($($PB -c 'Print :CFBundleVersion' "$t/Contents/Info.plist" 2>/dev/null))"
}
sv_drop() {   # $1 system path: remove it (kept aside for sv_restore)
  sv_backup "$1" || return 1
  rm -rf "${SV_MNT:?}$1"; [ ! -e "$SV_MNT$1" ]
}
sv_snapshot() {   # the new boot snapshot of the live system volume (keeps every other change on it)
  if [ "${N48_FAKE:-0}" = 1 ]; then
    log "(fake) bless --folder $SV_MNT/System/Library/CoreServices --bootefi --create-snapshot"
    [ "${N48_FAKE_BLESS_FAIL:-0}" != 1 ]; return
  fi
  bless --folder "$SV_MNT/System/Library/CoreServices" --bootefi --create-snapshot
}
gpub_real() { echo "$(dirname "$1")/.$(basename "$1").real"; }   # where the boot guard keeps the real folder while linked
gpub_link_undo() {   # $1 GPUBundles path: the real folder back at its own path; safe when there is no link
  [ -L "$1" ] || return 0
  r=$(gpub_real "$1")
  if [ -d "$r" ] && [ ! -L "$r" ]; then
    rm -f "$1" && mv "$r" "$1" && log "link removed: $1 is the real folder again"
  else
    rm -f "$1"; log "link removed: $1 ($r was missing)"
  fi
}
gpub_links_undo() { gpub_link_undo "$GPUB_METAL"; gpub_link_undo "$GPUB_VAD"; }
do_system_video() {   # $1 release dir
  REL=$1; P="$REL/payload"
  [ -f "$RECEIPT" ] || die "the driver was not installed by this installer (no receipt): nothing changed"
  [ "$(awk -F'\t' -v p="$GPUB_METAL" '$1=="file" && $2==p {print "y"; exit}' "$RECEIPT")" = y ] || die "the receipt lists no installed Navi48Metal.bundle: nothing changed"
  [ -d "$P" ] || die "release payload missing"
  [ "${N48_PAYLOAD_VERIFIED:-0}" = 1 ] || verify_payload "$REL"
  sysvideo_check "$P"
  [ -z "$SV_WHY" ] || { log "system volume: not changed ($SV_WHY)"; return 0; }
  work=$(mktemp -d); trap 'sysvol_umount; rm -rf "$work"' EXIT; trap 'exit 1' HUP INT TERM
  export N48_KEYS="${N48_KEYS:-$STATE/Signing}" N48_RCODESIGN="${N48_RCODESIGN:-$P/tools/rcodesign}"
  "$SIGN" sign "$SV_AV1" "$work/Navi48AV1Decoder.bundle" >/dev/null || die "the AV1 decoder could not be signed: system volume not changed"
  code_ok "$work/Navi48AV1Decoder.bundle" || die "the signed AV1 decoder does not verify: system volume not changed"
  dev=$(sysvol_device)
  # the receipt first: uninstall removes only what it finds, so a line for a copy that never arrived does no harm
  note_once sysvol-file "$SYS_AV1"
  sysvol_mount "$dev" || die "the system volume ($dev) could not be mounted: nothing changed"
  sysvol_sane || die "the mounted volume is not this Mac's writable macOS system volume: nothing changed"
  [ -d "$SV_MNT/System/Library/Video/Plug-Ins" ] || die "the system volume has no /System/Library/Video/Plug-Ins folder: nothing changed"
  sv_put "$work/Navi48AV1Decoder.bundle" "$SYS_AV1" || { sv_restore; die "the system copy of the AV1 decoder was refused: system volume as before, no new snapshot"; }
  sv_snapshot || { sv_restore; die "bless could not make the new boot snapshot: system volume as before, nothing changed"; }
  SV_TOUCHED=
  sysvol_umount
  note sysvol-snapshot "$(date '+%Y-%m-%d %H:%M:%S')"
  rm -f "$STATE/system-leftovers.txt"
  log "system volume: done, new boot snapshot made; the AV1 decoder works after the next restart"
}
do_system_video_remove() {   # the system copies listed in the receipt (or, after an uninstall that could not remove them, in system-leftovers.txt)
  list=
  [ -f "$RECEIPT" ] && list=$(awk -F'\t' '$1=="sysvol-file" {print $2}' "$RECEIPT")
  if [ -z "$list" ] && [ -f "$STATE/system-leftovers.txt" ]; then list=$(awk -F'\t' '$1=="sysvol-file" {print $2}' "$STATE/system-leftovers.txt"); fi
  [ -n "$list" ] || { log "system volume: nothing of the driver's is recorded there"; return 0; }
  [ "$(authroot)" = disabled ] || die "authenticated root is not off, so the system volume cannot be changed now: the copies stay"
  dev=$(sysvol_device); [ -n "$dev" ] || die "macOS does not run from a system snapshot here: the copies stay"
  work=$(mktemp -d); trap 'sysvol_umount; rm -rf "$work"' EXIT; trap 'exit 1' HUP INT TERM
  sysvol_mount "$dev" || die "the system volume ($dev) could not be mounted: the copies stay"
  sysvol_sane || die "the mounted volume is not this Mac's writable macOS system volume: the copies stay"
  n=0
  for p in $list; do
    sv_ours "$p" || { log "kept unexpected system path $p"; continue; }
    [ -e "$SV_MNT$p" ] || { log "system volume: $p is already gone"; continue; }
    sv_drop "$p" || { sv_restore; die "could not remove $p: system volume as before, no new snapshot"; }
    log "system volume: removed $p"; n=$((n + 1))
  done
  if [ "$n" -gt 0 ]; then
    sv_snapshot || { sv_restore; die "bless could not make the new boot snapshot: system volume as before, the copies stay"; }
    SV_TOUCHED=
    log "system volume: new boot snapshot made without the driver's copies; restart to use it"
  else
    log "system volume: nothing to remove (a macOS update replaces it): no new snapshot"
  fi
  sysvol_umount
  rm -f "$STATE/system-leftovers.txt"
}

# ---------- uninstall ----------
do_uninstall() {
  [ -f "$RECEIPT" ] || die "nothing to uninstall (no receipt)"
  work=$(mktemp -d); trap 'rm -rf "$work"' EXIT
  resolve_receipt_efi

  want_sha=$(receipt_value config-backup-sha256)
  if [ -n "$want_sha" ] && [ "$(sha_of "$BAK")" != "$want_sha" ]; then
    die "the pre-install config backup checksum does not match: nothing was removed"
  fi
  plutil -lint -s "$BAK" >/dev/null 2>&1 || die "the pre-install config backup is not a valid property list: nothing was removed"

  awk -F'\t' '$1=="moved-aside" {print $2}' "$RECEIPT" > "$work/moved-aside"
  while IFS= read -r f; do
    [ -z "$f" ] || [ -e "$f.rdna4-old" ] || die "cannot restore $f: $f.rdna4-old is missing; nothing was removed"
  done < "$work/moved-aside"

  awk -F'\t' '$1=="efi-moved-aside" {print $2}' "$RECEIPT" > "$work/efi-moved-aside"
  while IFS= read -r f; do
    [ -n "$f" ] || continue
    mapped=$(map_efi_path "$f")
    [ -e "$mapped" ] || die "cannot restore $(map_efi_path "${f%.rdna4-old-*}"): $mapped is missing; nothing was removed"
  done < "$work/efi-moved-aside"

  restore="$CFG.rdna4-restoring.$$"
  cp -p "$BAK" "$restore" || die "cannot stage the pre-install config: nothing was removed"
  plutil -lint -s "$restore" >/dev/null 2>&1 || { rm -f "$restore"; die "the staged config is invalid: nothing was removed"; }
  # The pre-install copy replaces config.plist whole. Everything the user changed in it since the install (an OpenCore update,
  # another kext, a boot-arg) would be gone without a trace, so the current file is kept beside it first. Not kept when the two
  # are the same file already. A copy that fails (EFI full) is said aloud and does not stop the uninstall.
  if ! cmp -s "$BAK" "$CFG"; then
    kept="$CFG.rdna4-before-uninstall-$(date +%Y%m%d-%H%M%S)"
    if cp -p "$CFG" "$kept" 2>/dev/null; then log "your current config.plist was kept as $kept (changes you made after the install are in it)"
    else rm -f "$kept" 2>/dev/null || true; log "WARNING: the current config.plist could not be copied before it is replaced (is the EFI partition full?)"; fi
  fi
  mv -f "$restore" "$CFG" || { rm -f "$restore"; die "cannot replace config.plist: nothing was removed"; }
  plutil -lint -s "$CFG" >/dev/null 2>&1 || die "config.plist is invalid after restore; files were kept"
  sync
  log "config.plist restored from $BAK"

  # the optional system-volume step: the links first (the real Metal / video driver folders back in place), then the system copies in
  # their own process (one mount, one snapshot). A failure there does not stop the uninstall: what is left is written to system-leftovers.txt.
  gpub_links_undo
  awk -F'\t' '$1=="gpubundle-link" {print $2}' "$RECEIPT" | while IFS= read -r g; do
    case "$g" in "$GPUB_METAL"|"$GPUB_VAD") ;; *) continue ;; esac
    r=$(gpub_real "$g"); if [ -d "$r" ] && [ ! -L "$r" ]; then rm -rf "$r"; log "removed $r"; fi
  done
  if [ -d "$SAFARI_DIR" ]; then rm -rf "$SAFARI_DIR" && log "removed $SAFARI_DIR (Safari's GPU path)" || log "WARNING: $SAFARI_DIR could not be removed"; fi
  if [ -n "$(awk -F'\t' '$1=="sysvol-file" {print $2}' "$RECEIPT")" ]; then
    if ! /bin/sh "$HERE/n48-install-root.sh" system-video-remove; then
      awk -F'\t' '$1=="sysvol-file"' "$RECEIPT" > "$STATE/system-leftovers.txt"
      log "WARNING: the system-volume copies could not be removed now (see above). They are listed in $STATE/system-leftovers.txt and stay until 'n48-install-root.sh system-video-remove' runs or a macOS update replaces the system volume (the Metal copy is no longer linked)."
    fi
  fi

  apps_lists_save   # 0.1.92: before /usr/local/navi48 goes
  settings_save     # rc6y: the RDNA4 Settings choices, before the flags and the NVRAM switches go
  vulkan_games_restore   # rc6c: before /usr/local/navi48/vulkan goes
  awk -F'\t' '$1=="efi-file" || $1=="file" {print $2}' "$RECEIPT" | while IFS= read -r f; do
    f=$(map_efi_path "$f")
    case "$f" in */EFI/OC/Kexts/*|*/EFI/OC/Tools/RDNA4|*/EFI/OC/config.plist.rdna4-pre|*/EFI/OC/rdna4-restore.txt|"$R"/Library/*|"$R"/usr/local/navi48*|"$R"/Applications/RDNA4/*) rm -rf "$f"; log "removed $f" ;; *) log "kept unexpected path $f" ;; esac
  done
  awk -F'\t' '$1=="moved-aside" {print $2}' "$RECEIPT" | while IFS= read -r f; do [ -e "$f.rdna4-old" ] && mv "$f.rdna4-old" "$f" && log "restored $f"; done
  awk -F'\t' '$1=="efi-moved-aside" {print $2}' "$RECEIPT" | while IFS= read -r f; do
    f=$(map_efi_path "$f"); mv "$f" "${f%.rdna4-old-*}" && log "restored ${f%.rdna4-old-*}"
  done
  awk -F'\t' '$1=="nvram" {print $2}' "$RECEIPT" | while IFS= read -r k; do sys nvram -d "$k" 2>/dev/null || true; done   # a key already gone (one-boot switch) must not stop the uninstall
  for k in navi48-s3 navi48-s3one navi48-s3multi navi48-s3regdiff navi48-n44 navi48-fan-curve navi48-fan-zero navi48-nativeboot navi48-gfxmax navi48-gfxcg navi48-idlex navi48-gva navi48-vcnrt; do sys nvram -d "$k" 2>/dev/null || true; done   # the settings the RDNA4 Settings app may have written (rc4p: and its RX 9060 XT step switches)
  rmdir "$R/Applications/RDNA4" 2>/dev/null || true
  rm -rf "$STATE/update-backup"; rm -f "$UPD_SUM"   # rc7f: what updates kept (copies of replaced files, payload sums)
  mv "$RECEIPT" "$RECEIPT.uninstalled-$(date +%Y%m%d-%H%M%S)"
  log "uninstalled; restart to finish (the signing chain stays in $STATE/Signing; delete it to withdraw its trust; your application lists stay in $USER_APPS for the next install)"
}

case "${1:-}" in
  find-efi) find_efi ;;
  release-efi) efi_release "" "" ;;                                                  # the user cancelled after find-efi / a plan
  plan) [ $# -eq 3 ] || die "usage: plan <efi-mount> <release-dir>"; with_efi_release "$2" quiet do_plan "$2" "$3" ;;
  install) [ $# -eq 3 ] || die "usage: install <efi-mount> <release-dir>"; with_efi_release "" "" do_install "$2" "$3" ;;
  update-plan) [ $# -eq 3 ] || die "usage: update-plan <efi-mount> <release-dir>"; with_efi_release "$2" quiet do_update_plan "$2" "$3" ;;
  update) [ $# -eq 3 ] || die "usage: update <efi-mount> <release-dir>"; with_efi_release "" "" do_update "$2" "$3" ;;
  driver-efi) driver_efis ;;
  installed) do_installed ;;
  uninstall) with_efi_release "" "" do_uninstall ;;
  settings-save) settings_save ;;                                                    # the two halves of "choices survive an update", for the tests
  settings-restore) [ $# -eq 2 ] || die "usage: settings-restore <card>"; RECEIPT=${N48_TEST_RECEIPT:-$RECEIPT}; settings_restore "$2" ;;
  system-video) [ $# -eq 2 ] || die "usage: system-video <release-dir>"; do_system_video "$2" ;;
  system-video-remove) [ $# -eq 1 ] || die "usage: system-video-remove"; do_system_video_remove ;;
  manifest) [ $# -eq 2 ] || die "usage: manifest <efi-mount>"
            [ -f "$2/EFI/OC/Kexts/Navi48Bringup.kext/Contents/Info.plist" ] || die "no Navi48Bringup.kext in $2/EFI/OC/Kexts"
            [ -d "$R/usr/local/navi48/desktop" ] || die "/usr/local/navi48/desktop is missing: copy the services first"
            gen_desktop_manifest "$2/EFI/OC/Kexts" ;;
  *) die "usage: find-efi | release-efi | plan <efi-mount> <release-dir> | install <efi-mount> <release-dir> | update-plan <efi-mount> <release-dir> | update <efi-mount> <release-dir> | driver-efi | installed | uninstall | manifest <efi-mount> | system-video <release-dir> | system-video-remove" ;;
esac
