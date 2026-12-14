#!/bin/sh
# rc7f: "update" of an installed driver in place (n48-install-root.sh update-plan / update / installed), all in fake mode: a fake OpenCore
# EFI, a fake system root (N48_ROOT), a folder for the mounted system volume (N48_SYSVOL), a stub signer, NVRAM in files (N48_NVRAM_DIR).
# Install v1, guard links, user state; update to v2 (only what differs, state kept, links redone, backups); update again (nothing);
# a release with other boot-args (config written, copy kept); uninstall after updates (the pre-install config comes back, nothing left).
set -eu

ROOT=$(cd "$(dirname "$0")/../.." && pwd)
SCRIPT="$ROOT/installer/n48-install-root.sh"
NBDIR="$ROOT/services/navi48/nb"
AUDIT=$(mktemp -d /tmp/n48-update-test.XXXXXX)
OSV=$(sw_vers -productVersion)
PB=/usr/libexec/PlistBuddy
TESTS=0
cleanup() {
  status=$?
  if [ "$status" -eq 0 ] && [ "${KEEP_UPDATE_AUDIT:-0}" != 1 ]; then rm -rf "$AUDIT"; else echo "update test artifacts: $AUDIT" >&2; fi
  exit "$status"
}
trap cleanup EXIT
fail() { echo "FAIL [$name]: $*" >&2; [ -f "$case_dir/out" ] && tail -20 "$case_dir/out" >&2; exit 1; }
ok() { TESTS=$((TESTS + 1)); }
expect_eq() { [ "$1" = "$2" ] || fail "expected '$2', got '$1': $3"; }
expect_dir() { [ -d "$1" ] && [ ! -L "$1" ] || fail "not a real folder: $1"; }
expect_link() { [ -L "$1" ] || fail "not a link: $1"; }
expect_absent() { [ ! -e "$1" ] && [ ! -L "$1" ] || fail "unexpected path: $1"; }
expect_grep() { grep -q -- "$1" "$2" || fail "'$1' not in $(basename "$2")"; }
expect_nogrep() { ! grep -q -- "$1" "$2" || fail "'$1' unexpectedly in $(basename "$2")"; }
count() { c=$(grep -c -- "$1" "$2" 2>/dev/null || true); echo "${c:-0}"; }

# ---------- fixtures ----------
STUB="$AUDIT/stub-sign.sh"
cat > "$STUB" <<'EOF'
#!/bin/sh
# stands in for n48-sign.sh: init / anchor / sign (a copy with a marker; refuses a bundle that carries SIGN-FAIL)
set -eu
case "$1" in
  init) mkdir -p "$N48_KEYS" ;;
  anchor) mkdir -p "$2/Contents"; plutil -create xml1 "$2/Contents/Info.plist" ;;
  sign) [ ! -e "$2/Contents/SIGN-FAIL" ] || exit 1; [ ! -e "$3" ] || exit 1; cp -R "$2" "$3"; printf 'stub-signed\n' > "$3/Contents/_CodeSignature/stub-signature" ;;
  *) exit 2 ;;
esac
EOF
chmod +x "$STUB"

bundle() {   # $1 folder, $2 executable name, $3 version, $4 content
  mkdir -p "$1/Contents/MacOS" "$1/Contents/_CodeSignature" "$1/Contents/Resources"
  plutil -create xml1 "$1/Contents/Info.plist"
  $PB -c "Add :CFBundleVersion string $3" "$1/Contents/Info.plist"
  $PB -c "Add :CFBundleExecutable string $2" "$1/Contents/Info.plist"
  $PB -c "Add :CFBundleIdentifier string test.$2" "$1/Contents/Info.plist"
  printf '%s\n' "$4" > "$1/Contents/MacOS/$2"
  printf 'seal of %s\n' "$4" > "$1/Contents/_CodeSignature/CodeResources"
  printf 'resource of %s\n' "$4" > "$1/Contents/Resources/lib.dylib"
}

fixture() {   # $1 case name; sets case_dir root efi rel sv P G REAL V VREAL NB
  name=$1
  test_card=navi48
  case_dir="$AUDIT/$name"; root="$case_dir/root"; efi="$case_dir/efi"; rel="$case_dir/rel"; sv="$case_dir/sysvol"
  P="$rel/payload"; G="$root/Library/GPUBundles/Navi48Metal.bundle"; REAL="$root/Library/GPUBundles/.Navi48Metal.bundle.real"
  V="$root/Library/GPUBundles/Navi48VADriver.bundle"; VREAL="$root/Library/GPUBundles/.Navi48VADriver.bundle.real"
  NB="$root/usr/local/navi48/nb"
  mkdir -p "$root" "$efi/EFI/OC/Kexts" "$P/EFI-Kexts" "$P/GPUBundles" "$P/VideoPlugIns" "$P/defaults" "$P/navi48/nb" "$P/tools"
  : > "$efi/EFI/OC/OpenCore.efi"
  c="$efi/EFI/OC/config.plist"; plutil -create xml1 "$c"
  for e in ":Kernel dict" ":Kernel:Add array" ":Misc dict" ":Misc:Security dict" ":Misc:Security:Vault string Optional" \
           ":NVRAM dict" ":NVRAM:Add dict" ":NVRAM:Delete dict"; do $PB -c "Add $e" "$c"; done
  bundle "$P/EFI-Kexts/Navi48Bringup.kext" Navi48Bringup 0.1.91 bringup
  bundle "$P/EFI-Kexts/Lilu.kext" Lilu 1.7.3 lilu
  bundle "$P/EFI-Kexts/AMFIAnchor.kext" AMFIAnchor 0.1.2 amfianchor
  bundle "$P/GPUBundles/Navi48Metal.bundle" Navi48Metal 237 metal-237
  bundle "$P/GPUBundles/Navi48VADriver.bundle" Navi48VADriver 511 va-511
  bundle "$P/VideoPlugIns/Navi48AV1Decoder.bundle" Navi48AV1Decoder 1.0 av1-1.0
  printf 'navi48bringup=1\n' > "$P/defaults/navi48.bootargs"
  printf 'navi48-gva=1\n' > "$P/defaults/navi48.nvram"
  cp "$NBDIR/nbguard.sh" "$NBDIR/gpubundle-links.sh" "$P/navi48/nb/"
  mkdir -p "$sv/System/Library/Extensions" "$sv/System/Library/CoreServices" "$sv/System/Library/Video/Plug-Ins"
  plutil -create xml1 "$sv/System/Library/CoreServices/SystemVersion.plist"
  $PB -c "Add :ProductVersion string $OSV" "$sv/System/Library/CoreServices/SystemVersion.plist"
  AUTH=enabled; BLESSFAIL=0; SYSVOL=$sv
}

run() {   # n48-install-root.sh <args> in fake mode; output appended to $case_dir/out
  N48_ROOT="$root" N48_FAKE=1 N48_CARD="$test_card" N48_SIGN_TOOL="$STUB" N48_SYSVOL="$SYSVOL" N48_AUTHROOT="$AUTH" \
    N48_FAKE_BLESS_FAIL="$BLESSFAIL" N48_EFI="$efi" /bin/sh "$SCRIPT" "$@" >> "$case_dir/out" 2>&1
}
boot_guard() {
  N48G_GPUB="$root/Library/GPUBundles" N48G_SYSEXT="$sv/System/Library/Extensions" N48G_DATA="$root/$SD" N48G_DIR="$NB" \
    N48G_LOG="$case_dir/guard.log" /bin/sh "$NB/gpubundle-links.sh"
}
SD=System/Library/CoreServices/CoreTypes.bundle/Contents/Library/RDNA4   # Safari's GPU path (rc7l)
receipt="Library/Application Support/RDNA4/receipt.txt"
ST="Library/Application Support/RDNA4"
blesses() { count "(fake) bless" "$case_dir/out"; }
SM=System/Library/Extensions/Navi48Metal.bundle
upd() { : > "$case_dir/upd"; N48_LOADED_UUID=${LOADED:-$(head -1 "$efi/EFI/OC/Kexts/Navi48Bringup.kext/Contents/MacOS/Navi48Bringup" 2>/dev/null)} N48_ROOT="$root" N48_FAKE=1 N48_CARD="$test_card" N48_SIGN_TOOL="$STUB" N48_SYSVOL="$SYSVOL" N48_AUTHROOT="$AUTH" \
          N48_EFI="$efi" N48_NVRAM_DIR="$nv" /bin/sh "$SCRIPT" "$@" > "$case_dir/upd" 2>&1; }
v2() {   # the next release, in place of $rel: new kernel, new Metal, one service file changed
  bundle "$P/EFI-Kexts/Navi48Bringup.kext" Navi48Bringup 0.1.92 bringup-92
  bundle "$P/GPUBundles/Navi48Metal.bundle" Navi48Metal 238 metal-238
  printf 'new service\n' > "$P/navi48/nb/new-helper.sh"
  mkdir -p "$P/LaunchAgents"; printf 'agent\n' > "$P/LaunchAgents/com.navi48.test-agent.plist"   # rc7n: a new user-session agent
}

# ---------- 1. install v1, the guard links, the user's own state ----------
fixture update; AUTH=disabled; nv="$case_dir/nvram"; mkdir -p "$nv"
mkdir -p "$P/navi48/apps"; printf 'Chess\nMaps\n' > "$P/navi48/apps/allow.txt"
run install "$efi" "$rel" || fail "install failed"
expect_grep "^done	ok" "$root/$receipt"
boot_guard; expect_link "$G"; expect_link "$V"
cfg0=$(openssl dgst -sha256 "$efi/EFI/OC/config.plist" | awk '{print $NF}')
printf 'guard state\n' > "$NB/state"; printf 'Chess\nMaps\nMyApp\n' > "$root/usr/local/navi48/apps/allow.txt"
printf 0 > "$nv/navi48-gva"                            # the user turned hardware video off (the card's default is 1)
printf '45:30,90:80' > "$nv/navi48-fan-curve"          # an RDNA4 Settings choice
upd installed; expect_eq "$(cat "$case_dir/upd")" "installed 237" "installed says the Metal version"
ok

# ---------- 2. nothing new: update-plan and update say so and change nothing ----------
upd update-plan "$efi" "$rel" || fail "plan refused"; expect_grep "Nothing to update" "$case_dir/upd"
upd update "$efi" "$rel" || fail "update refused"; expect_grep "nothing to update" "$case_dir/upd"
expect_absent "$root/$ST/update-backup"; expect_link "$G"
ok

# ---------- 3. v2: the plan lists exactly the new parts; the update replaces only them and keeps every state ----------
v2
upd update-plan "$efi" "$rel" || fail "plan refused"
expect_grep "kernel 0.1.91, Metal 237 -> kernel 0.1.92, Metal 238" "$case_dir/upd"
expect_grep "Navi48Bringup.kext: 0.1.91 -> 0.1.92" "$case_dir/upd"; expect_grep "Navi48Metal.bundle: 237 -> 238" "$case_dir/upd"
expect_grep "services): 1 file" "$case_dir/upd"; expect_grep "/Library/LaunchAgents/com.navi48.test-agent.plist" "$case_dir/upd"
expect_nogrep "Navi48VADriver" "$case_dir/upd"; expect_nogrep "config.plist" "$case_dir/upd"; expect_nogrep "NVRAM" "$case_dir/upd"
upd update "$efi" "$rel" || fail "update failed"
expect_grep "updated for navi48" "$case_dir/upd"
expect_eq "$($PB -c 'Print :CFBundleVersion' "$efi/EFI/OC/Kexts/Navi48Bringup.kext/Contents/Info.plist")" 0.1.92 "EFI kext replaced"
expect_eq "$(cat "$efi/EFI/OC/Kexts/Navi48Bringup.kext/Contents/MacOS/Navi48Bringup")" bringup-92 "EFI kext content"
expect_eq "$(ls "$efi/EFI/OC/Kexts" | grep -c rdna4-old || true)" 0 "no old copy left on the EFI"
expect_eq "$(openssl dgst -sha256 "$efi/EFI/OC/config.plist" | awk '{print $NF}')" "$cfg0" "config.plist not written"
expect_link "$G"; expect_dir "$REAL"; expect_eq "$(cat "$REAL/Contents/MacOS/Navi48Metal")" metal-238 "Metal replaced"
[ -f "$REAL/Contents/_CodeSignature/stub-signature" ] || fail "Metal not signed"
expect_eq "$(readlink "$G")" "$root/$SD/Navi48Metal.bundle" "Safari's GPU path made again by the update"
expect_eq "$(stat -f %i "$G/Contents/MacOS/Navi48Metal")" "$(stat -f %i "$REAL/Contents/MacOS/Navi48Metal")" "second name = the same file (hard link)"
expect_absent "$sv/$SM"; expect_eq "$(count "(fake) bless" "$case_dir/upd")" 0 "no snapshot: the AV1 decoder did not change"
expect_eq "$(cat "$NB/state")" "guard state" "guard state kept"
expect_eq "$(cat "$root/usr/local/navi48/nb/new-helper.sh")" "new service" "service file added"
expect_eq "$(cat "$root/Library/LaunchAgents/com.navi48.test-agent.plist")" "agent" "agent added"
expect_eq "$(count "^file	$root/Library/LaunchAgents/com.navi48.test-agent.plist$" "$root/$receipt")" 1 "agent in the receipt"
expect_grep "^MyApp$" "$root/usr/local/navi48/apps/allow.txt"
expect_nogrep "(fake) nvram navi48-gva" "$case_dir/upd"; expect_grep "(fake) nvram navi48-fan-curve=45:30,90:80" "$case_dir/upd"
expect_eq "$(count "^file	$G$" "$root/$receipt")" 1 "receipt line not repeated"
expect_eq "$(count "^update	" "$root/$receipt")" 1 "update in the receipt"
bk=$(ls -d "$root/$ST/update-backup"/*/ | head -1)
expect_eq "$(cat "$bk/efi/Navi48Bringup.kext/Contents/MacOS/Navi48Bringup")" bringup "old EFI kext kept on the main disk"
expect_eq "$(cat "$bk/GPUBundles/Navi48Metal.bundle/Contents/MacOS/Navi48Metal")" metal-237 "old Metal kept"
expect_grep "^Navi48Metal	" "$root/$ST/installed-payload.txt"
boot_guard; expect_link "$G"; expect_eq "$(readlink "$G")" "$root/$SD/Navi48Metal.bundle" "the guard keeps the link"
[ ! -s "$case_dir/guard.log" ] || fail "the guard repaired something after install / update: $(cat "$case_dir/guard.log")"
upd installed; expect_eq "$(cat "$case_dir/upd")" "installed 238" "installed after the update"
ok

# ---------- 4. the same release again: nothing (the signed Metal is known by the payload sum) ----------
upd update "$efi" "$rel" || fail "update refused"; expect_grep "nothing to update" "$case_dir/upd"
ok

# ---------- 5. a release with other driver boot-args: config.plist written, its copy kept; three updates keep two backups ----------
printf 'navi48bringup=1 navi48-new=2\n' > "$P/defaults/navi48.bootargs"
upd update-plan "$efi" "$rel" || fail "plan refused"; expect_grep "boot-args after:  navi48bringup=1 navi48-new=2" "$case_dir/upd"
sleep 1; upd update "$efi" "$rel" || fail "update failed"
expect_eq "$($PB -c "Print :NVRAM:Add:7C436110-AB2A-4BBB-A880-FE41995C9F82:boot-args" "$efi/EFI/OC/config.plist")" "navi48bringup=1 navi48-new=2" "boot-args"
bk=$(ls -d "$root/$ST/update-backup"/*/ | sort | tail -1)
expect_eq "$(openssl dgst -sha256 "$bk/config.plist" | awk '{print $NF}')" "$cfg0" "config copy before the update"
bundle "$P/GPUBundles/Navi48Metal.bundle" Navi48Metal 239 metal-239; sleep 1; upd update "$efi" "$rel" || fail "update failed"
expect_eq "$(ls -d "$root/$ST/update-backup"/*/ | wc -l | tr -d ' ')" 2 "two newest backups kept"
ok

# ---------- 6. uninstall after updates: the pre-install config, nothing of the driver or the updates left ----------
pre=$(awk -F'\t' '$1=="config-backup" {print $2}' "$root/$receipt")
run uninstall || fail "uninstall failed"
expect_eq "$(openssl dgst -sha256 "$efi/EFI/OC/config.plist" | awk '{print $NF}')" "$(openssl dgst -sha256 "$pre" | awk '{print $NF}')" "pre-install config back"
expect_absent "$efi/EFI/OC/Kexts/Navi48Bringup.kext"; expect_absent "$G"; expect_absent "$REAL"; expect_absent "$root/usr/local/navi48"
expect_absent "$root/$ST/update-backup"; expect_absent "$root/$ST/installed-payload.txt"; expect_absent "$sv/$SM"; expect_absent "$root/$SD"
expect_absent "$root/Library/LaunchAgents/com.navi48.test-agent.plist"
upd installed; expect_eq "$(cat "$case_dir/upd")" "not-installed" "installed after uninstall"
upd update "$efi" "$rel" && fail "update without an install"; expect_grep "no receipt" "$case_dir/upd"
ok

# ---------- 7. a receipt for the other card, or an unfinished install: refused, nothing changed ----------
fixture othercard; AUTH=enabled; nv="$case_dir/nvram"; mkdir -p "$nv"
run install "$efi" "$rel" || fail "install failed"
sed -i '' 's/^card	navi48$/card	navi44/' "$root/$receipt"
v2; upd update "$efi" "$rel" && fail "update for another card"; expect_grep "installed for navi44" "$case_dir/upd"
sed -i '' -e 's/^card	navi44$/card	navi48/' -e '/^done	ok$/d' "$root/$receipt"
upd update "$efi" "$rel" && fail "update of an unfinished install"; expect_grep "did not finish" "$case_dir/upd"
expect_eq "$(cat "$efi/EFI/OC/Kexts/Navi48Bringup.kext/Contents/MacOS/Navi48Bringup")" bringup "nothing changed"
ok

# ---------- 8. the pre-install config backup was deleted from the EFI by hand: the update still runs, with a warning ----------
fixture nobackup; AUTH=enabled; nv="$case_dir/nvram"; mkdir -p "$nv"
run install "$efi" "$rel" || fail "install failed"
rm -f "$(awk -F'\t' '$1=="config-backup" {print $2}' "$root/$receipt")"
v2; upd update-plan "$efi" "$rel" || fail "plan refused without the backup"; expect_grep "RDNA4 Uninstall does" "$case_dir/upd"
upd update "$efi" "$rel" || fail "update refused without the backup"; expect_grep "WARNING: the pre-install config backup" "$case_dir/upd"
expect_eq "$(cat "$efi/EFI/OC/Kexts/Navi48Bringup.kext/Contents/MacOS/Navi48Bringup")" bringup-92 "updated anyway"
run uninstall && fail "uninstall without the backup"; expect_grep "ERROR" "$case_dir/out"
ok

# ---------- 9. the EFI is the user's choice: one without the driver is refused; one whose kext is not the running one gets a warning ----------
fixture choice; AUTH=enabled; nv="$case_dir/nvram"; mkdir -p "$nv"
run install "$efi" "$rel" || fail "install failed"; v2
other="$case_dir/efi-other"; mkdir -p "$other/EFI/OC/Kexts"; cp -p "$efi/EFI/OC/config.plist" "$other/EFI/OC/config.plist"
: > "$case_dir/upd"; N48_LOADED_UUID=bringup N48_ROOT="$root" N48_FAKE=1 N48_CARD=navi48 N48_SIGN_TOOL="$STUB" N48_AUTHROOT="$AUTH" N48_NVRAM_DIR="$nv" \
  /bin/sh "$SCRIPT" update-plan "$other" "$rel" > "$case_dir/upd" 2>&1 && fail "update of an EFI without the driver"
expect_grep "holds no Navi48Bringup.kext" "$case_dir/upd"
N48_EFI="$efi" N48_EFI2="$other" N48_LOADED_UUID=bringup N48_ROOT="$root" N48_FAKE=1 /bin/sh "$SCRIPT" driver-efi > "$case_dir/de" 2>&1
expect_eq "$(cut -f2 "$case_dir/de")" "$efi" "driver-efi names the EFI with the running kext"
LOADED=another-kext; upd update-plan "$efi" "$rel" || fail "plan refused"; expect_grep "is NOT the one this Mac started with" "$case_dir/upd"
LOADED=; upd update-plan "$efi" "$rel" || fail "plan refused"; expect_nogrep "NOT the one" "$case_dir/upd"
ok

# ---------- 10. an install that stops half way puts config.plist back by itself; Uninstall then clears the rest and Install works ----------
fixture halfway; AUTH=enabled; nv="$case_dir/nvram"; mkdir -p "$nv"
cfg_before=$(openssl dgst -sha256 "$efi/EFI/OC/config.plist" | awk '{print $NF}')
# the services' Python does not run: do_install stops AFTER config.plist was edited
mkdir -p "$P/python/bin" "$P/python/lib/pkgconfig" "$P/python/share/man/man1"; printf '#!/bin/sh\nexit 1\n' > "$P/python/bin/python3.12"; chmod +x "$P/python/bin/python3.12"
run install "$efi" "$rel" && fail "an install with a broken Python went through"
expect_grep "the bundled Python does not run" "$case_dir/out"
expect_grep "config.plist was put back as it was before" "$case_dir/out"
expect_grep "run RDNA4 Uninstall" "$case_dir/out"
expect_eq "$(openssl dgst -sha256 "$efi/EFI/OC/config.plist" | awk '{print $NF}')" "$cfg_before" "config.plist is the pre-install one again"
expect_nogrep "^done	ok" "$root/$receipt"
expect_absent "$efi/EFI/OC/config.plist.rdna4-restore"
run uninstall || fail "uninstall after a half install"
expect_eq "$(openssl dgst -sha256 "$efi/EFI/OC/config.plist" | awk '{print $NF}')" "$cfg_before" "config.plist unchanged by the uninstall"
expect_absent "$efi/EFI/OC/Kexts/Navi48Bringup.kext"; expect_absent "$root/$receipt"
rm -rf "$P/python"
run install "$efi" "$rel" || fail "install after the clean-up failed"
expect_grep "^done	ok" "$root/$receipt"
ok

# ---------- 11. a stop BEFORE config.plist is edited says so and leaves it alone ----------
fixture early; AUTH=enabled; nv="$case_dir/nvram"; mkdir -p "$nv"
cfg_before=$(openssl dgst -sha256 "$efi/EFI/OC/config.plist" | awk '{print $NF}')
: > "$P/GPUBundles/Navi48Metal.bundle/Contents/SIGN-FAIL"
run install "$efi" "$rel" && fail "an install with a bundle that cannot be signed went through"
expect_grep "config.plist was not changed yet" "$case_dir/out"
expect_eq "$(openssl dgst -sha256 "$efi/EFI/OC/config.plist" | awk '{print $NF}')" "$cfg_before" "config.plist untouched"
ok

# ---------- 12. config.plist cannot be copied (EFI read-only or full): nothing is written, no receipt, Install can be run again ----------
if [ "$(id -u)" != 0 ]; then
  fixture nocopy; AUTH=enabled; nv="$case_dir/nvram"; mkdir -p "$nv"
  chmod 555 "$efi/EFI/OC"
  run install "$efi" "$rel" && { chmod 755 "$efi/EFI/OC"; fail "an install without a config copy went through"; }
  chmod 755 "$efi/EFI/OC"
  expect_grep "nothing changed" "$case_dir/out"
  expect_absent "$root/$receipt"; expect_absent "$efi/EFI/OC/Kexts/Navi48Bringup.kext"
  run install "$efi" "$rel" || fail "install after the EFI became writable failed"
  expect_grep "^done	ok" "$root/$receipt"
  ok
fi

# ---------- 13. a kext copy to the EFI that fails leaves the old kext whole under its name ----------
fixture kextcopy; AUTH=enabled; nv="$case_dir/nvram"; mkdir -p "$nv"
bundle "$efi/EFI/OC/Kexts/Lilu.kext" Lilu 1.6.0 old-lilu
if [ "$(id -u)" != 0 ]; then
  chmod 000 "$P/EFI-Kexts/Lilu.kext/Contents/MacOS/Lilu"
  run install "$efi" "$rel" && { chmod 644 "$P/EFI-Kexts/Lilu.kext/Contents/MacOS/Lilu"; fail "an install with an unreadable Lilu went through"; }
  chmod 644 "$P/EFI-Kexts/Lilu.kext/Contents/MacOS/Lilu"
  expect_eq "$(cat "$efi/EFI/OC/Kexts/Lilu.kext/Contents/MacOS/Lilu")" old-lilu "the EFI's own Lilu is still whole"
  expect_absent "$efi/EFI/OC/Kexts/Lilu.kext.rdna4-new"
  ok
fi

# The sensor package adds one plugin after VirtualSMC and tracks it for uninstall.
fixture smc; test_card=navi44; nv="$case_dir/nvram"; mkdir -p "$nv"
cp "$P/defaults/navi48.bootargs" "$P/defaults/navi44.bootargs"
: > "$P/defaults/navi44.nvram"
oc="$efi/EFI/OC"; plugin=SMCNavi48GPU.kext
bundle "$oc/Kexts/VirtualSMC.kext" VirtualSMC 1.3.7 virtualsmc
$PB -c 'Add :Kernel:Add:0 dict' "$c"
$PB -c 'Add :Kernel:Add:0:BundlePath string VirtualSMC.kext' "$c"
$PB -c 'Add :Kernel:Add:0:Enabled bool true' "$c"
cp "$c" "$case_dir/original.plist"
run install "$efi" "$rel" || fail 'initial installation'
bundle "$P/EFI-Kexts/$plugin" SMCNavi48GPU 1.2.0 smc
cp "$c" "$case_dir/before.plist"
upd update-plan "$efi" "$rel" || fail 'SMC update plan'
expect_grep 'SMCNavi48GPU.kext: none -> 1.2.0' "$case_dir/upd"
cmp "$c" "$case_dir/before.plist" || fail 'update plan changed the config'
expect_absent "$oc/Kexts/$plugin"
upd update "$efi" "$rel" || fail 'SMC update'
expect_dir "$oc/Kexts/$plugin"
expect_grep "efi-file.*SMCNavi48GPU.kext" "$root/$receipt"
entries=$($PB -c 'Print :Kernel:Add' "$c" | awk '/BundlePath = / {print $3}')
expect_eq "$(printf '%s\n' "$entries" | awk '/^VirtualSMC.kext$/ {getline; print}')" "$plugin" 'VirtualSMC dependency order'
upd update-plan "$efi" "$rel" || fail 'repeat SMC plan'
expect_grep 'Nothing to update' "$case_dir/upd"
run uninstall || fail 'uninstall after SMC update'
expect_absent "$oc/Kexts/$plugin"; expect_dir "$oc/Kexts/VirtualSMC.kext"
cmp "$c" "$case_dir/original.plist" || fail 'SMC uninstall failed to restore config'
ok

run install "$efi" "$rel" || fail 'fresh SMC install'
expect_dir "$oc/Kexts/$plugin"
expect_grep 'SMCNavi48GPU.kext' "$c"
run uninstall || fail 'fresh SMC uninstall'
expect_absent "$oc/Kexts/$plugin"
bundle "$oc/Kexts/$plugin" SMCNavi48GPU 1.1.2 manual
run plan "$efi" "$rel" || fail 'existing plugin plan'
expect_grep 'manually installed SMCNavi48GPU' "$case_dir/out"
run install "$efi" "$rel" || fail 'install with existing plugin'
expect_nogrep 'SMCNavi48GPU' "$c"
run uninstall || fail 'uninstall with existing plugin'
expect_eq "$(cat "$oc/Kexts/$plugin/Contents/MacOS/SMCNavi48GPU")" manual 'manual plugin kept'
$PB -c 'Set :Kernel:Add:0:Enabled false' "$c"
run plan "$efi" "$rel" || fail 'disabled VirtualSMC plan'
expect_grep 'requires an enabled VirtualSMC' "$case_dir/out"
ok

echo "update test: $TESTS cases passed"
