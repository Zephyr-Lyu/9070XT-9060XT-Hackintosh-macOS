#!/bin/sh
# Safari's GPU path (rc7l: second names of the GPU bundles under the CoreTypes firmlink, made by the installer, repaired by the boot
# guard's nb/gpubundle-links.sh) and the optional system-volume step (the AV1 decoder; before rc7l also Safari's copies) of
# n48-install-root.sh,
# all in fake mode: a fake OpenCore EFI, a fake system root (N48_ROOT), a folder standing for the mounted system volume (N48_SYSVOL),
# a stub signer. Nothing is mounted, blessed, signed or installed on this Mac.
set -eu

ROOT=$(cd "$(dirname "$0")/../.." && pwd)
SCRIPT="$ROOT/installer/n48-install-root.sh"
NBDIR="$ROOT/services/navi48/nb"
AUDIT=$(mktemp -d /tmp/n48-sysvideo-test.XXXXXX)
OSV=$(sw_vers -productVersion)
PB=/usr/libexec/PlistBuddy
TESTS=0

cleanup() {
  status=$?
  if [ "$status" -eq 0 ] && [ "${KEEP_SYSVIDEO_AUDIT:-0}" != 1 ]; then rm -rf "$AUDIT"; else echo "system video test artifacts: $AUDIT" >&2; fi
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
  N48_ROOT="$root" N48_FAKE=1 N48_CARD=navi48 N48_SIGN_TOOL="$STUB" N48_SYSVOL="$SYSVOL" N48_AUTHROOT="$AUTH" \
    N48_FAKE_BLESS_FAIL="$BLESSFAIL" N48_EFI="$efi" /bin/sh "$SCRIPT" "$@" >> "$case_dir/out" 2>&1
}
plan() { : > "$case_dir/plan"; N48_ROOT="$root" N48_FAKE=1 N48_CARD=navi48 N48_AUTHROOT="$AUTH" /bin/sh "$SCRIPT" plan "$efi" "$rel" > "$case_dir/plan" 2>&1; }
boot_guard() {   # one start: the installed guard helper with this case's paths
  N48G_GPUB="$root/Library/GPUBundles" N48G_SYSEXT="$sv/System/Library/Extensions" N48G_DATA="$root/$SD" N48G_DIR="$NB" \
    N48G_LOG="$case_dir/guard.log" /bin/sh "$NB/gpubundle-links.sh"
}
SD=System/Library/CoreServices/CoreTypes.bundle/Contents/Library/RDNA4
safari_ok() {   # both GPUBundles paths link to their second name, made of the real folder's own files
  expect_link "$G"; expect_dir "$REAL"; expect_link "$V"; expect_dir "$VREAL"
  expect_eq "$(readlink "$G")" "$root/$SD/Navi48Metal.bundle" "Metal link target"
  expect_eq "$(readlink "$V")" "$root/$SD/Navi48VADriver.bundle" "video driver link target"
  expect_eq "$(stat -f %i "$root/$SD/Navi48Metal.bundle/Contents/MacOS/Navi48Metal")" "$(stat -f %i "$REAL/Contents/MacOS/Navi48Metal")" "Metal: hard link"
  expect_eq "$(stat -f %i "$root/$SD/Navi48VADriver.bundle/Contents/MacOS/Navi48VADriver")" "$(stat -f %i "$VREAL/Contents/MacOS/Navi48VADriver")" "video driver: hard link"
}
lines() { if [ -f "$1" ]; then wc -l < "$1" | tr -d ' '; else echo 0; fi; }
receipt="Library/Application Support/RDNA4/receipt.txt"
blesses() { count "(fake) bless" "$case_dir/out"; }
SM=System/Library/Extensions/Navi48Metal.bundle
SV=System/Library/Extensions/Navi48VADriver.bundle
SA=System/Library/Video/Plug-Ins/Navi48AV1Decoder.bundle

# ---------- 1. authenticated root on: no system volume, Safari's GPU path made at once, everything removed again ----------
fixture authroot_on
plan || fail "plan failed"
expect_grep "macOS system volume: not changed (authenticated root is on" "$case_dir/plan"
expect_grep "Safari's GPU path" "$case_dir/plan"
run install "$efi" "$rel" || fail "install failed"
expect_grep "^done	ok" "$root/$receipt"
expect_nogrep "^sysvol-file" "$root/$receipt"
expect_absent "$sv/$SM"; expect_absent "$sv/$SV"; expect_absent "$sv/$SA"; expect_absent "$NB/metal-system-link"; expect_absent "$NB/vadriver-system-link"
expect_eq "$(blesses)" 0 "no snapshot with authenticated root on"
safari_ok
expect_eq "$(count "^safari-gpu	" "$root/$receipt")" 1 "Safari's GPU path in the receipt"
expect_eq "$(count "^gpubundle-link	" "$root/$receipt")" 2 "both links in the receipt"
boot_guard; boot_guard
expect_eq "$(lines "$case_dir/guard.log")" 0 "the guard is silent after the install"
run uninstall || fail "uninstall failed"
expect_absent "$root/$receipt"; expect_absent "$G"; expect_absent "$V"; expect_absent "$REAL"; expect_absent "$VREAL"; expect_absent "$root/$SD"
expect_eq "$(blesses)" 0 "no snapshot on uninstall"
ok

# ---------- 2. authenticated root off: the AV1 decoder on the system volume (one snapshot), Safari's path on the Data volume; the guard
# repairs (driver replaced by hand, folder cleaned by a macOS update), the switch, re-run, uninstall ----------
fixture full
AUTH=disabled
plan || fail "plan failed"
expect_grep "macOS system volume (optional" "$case_dir/plan"
expect_grep "+ /$SA" "$case_dir/plan"
expect_nogrep "+ /$SM" "$case_dir/plan"; expect_nogrep "+ /$SV" "$case_dir/plan"
run install "$efi" "$rel" || fail "install failed"
expect_grep "^done	ok" "$root/$receipt"
expect_dir "$sv/$SA"; expect_absent "$sv/$SM"; expect_absent "$sv/$SV"
[ -f "$sv/$SA/Contents/_CodeSignature/stub-signature" ] || fail "AV1 decoder was not signed before the copy"
expect_eq "$(blesses)" 1 "one snapshot for the AV1 decoder"
expect_eq "$(count "(fake) mount" "$case_dir/out")" 1 "one mount"
expect_eq "$(count "^sysvol-file" "$root/$receipt")" 1 "one system file in the receipt"
expect_absent "$NB/metal-system-link"; expect_absent "$NB/vadriver-system-link"
safari_ok
boot_guard; boot_guard
expect_eq "$(lines "$case_dir/guard.log")" 0 "silent while all is in order"
ok
# a driver replaced by hand (new files in the real folder): the guard makes the second name again, once
rm "$REAL/Contents/MacOS/Navi48Metal"; printf 'metal-238\n' > "$REAL/Contents/MacOS/Navi48Metal"
boot_guard; boot_guard
safari_ok
expect_eq "$(cat "$G/Contents/MacOS/Navi48Metal")" metal-238 "Safari sees the new driver"
expect_eq "$(count "Metal link:.*made again" "$case_dir/guard.log")" 1 "made again once"
expect_eq "$(lines "$case_dir/guard.log")" 1 "the video driver untouched"
ok
# a macOS update that cleaned the folder: both made again
rm -rf "${root:?}/$SD"
boot_guard
safari_ok
expect_eq "$(lines "$case_dir/guard.log")" 3 "both made again"
ok
# switched off (RDNA4 Settings): the real folders back, the second names gone; on again: back
: > "$NB/no-safari-gpu"
boot_guard; boot_guard
expect_dir "$G"; expect_absent "$REAL"; expect_dir "$V"; expect_absent "$VREAL"; expect_absent "$root/$SD"
expect_eq "$(count "switched off" "$case_dir/guard.log")" 2 "each switched off once"
rm -f "$NB/no-safari-gpu"
boot_guard
safari_ok
ok
# re-run of the system step while linked: the links are not its business any more; receipt lines not repeated
run system-video "$rel" || fail "re-run failed"
safari_ok
expect_eq "$(blesses)" 2 "one more snapshot"
expect_eq "$(count "^sysvol-file" "$root/$receipt")" 1 "receipt line not repeated"
ok
# uninstall while linked: links undone, real folders and second names removed, the AV1 decoder removed with ONE snapshot
b=$(blesses)
run uninstall || fail "uninstall failed"
expect_absent "$G"; expect_absent "$REAL"; expect_absent "$V"; expect_absent "$VREAL"; expect_absent "$root/$SD"
expect_absent "$sv/$SA"
expect_absent "$root/usr/local/navi48"; expect_absent "$root/$receipt"
expect_absent "$root/Library/Application Support/RDNA4/system-leftovers.txt"
expect_eq "$(blesses)" $((b + 1)) "one snapshot for the removal"
ok

# ---------- 3. no AV1 decoder in the payload: the system volume is not touched at all ----------
fixture no_av1
AUTH=disabled
rm -rf "$P/VideoPlugIns"
plan || fail "plan failed"
expect_grep "no AV1 decoder" "$case_dir/plan"
run install "$efi" "$rel" || fail "install failed"
expect_absent "$sv/$SM"; expect_absent "$sv/$SV"; expect_absent "$sv/$SA"
expect_eq "$(count "(fake) mount" "$case_dir/out")" 0 "not mounted"
expect_nogrep "^sysvol-file" "$root/$receipt"
safari_ok
ok

# ---------- 4. bless fails: the older AV1 copy that was there is put back; Safari's path is made anyway ----------
fixture bless_fail
AUTH=disabled; BLESSFAIL=1
bundle "$sv/$SA" Navi48AV1Decoder 0.9 av1-0.9-old
run install "$efi" "$rel" || fail "install failed"
expect_grep "^done	ok" "$root/$receipt"
expect_grep "step refused" "$case_dir/out"
expect_eq "$(cat "$sv/$SA/Contents/MacOS/Navi48AV1Decoder")" av1-0.9-old "old system copy restored"
safari_ok
ok

# ---------- 5. the AV1 decoder cannot be signed: refused before the system volume is mounted ----------
fixture sign_fail
AUTH=disabled
: > "$P/VideoPlugIns/Navi48AV1Decoder.bundle/Contents/SIGN-FAIL"
run install "$efi" "$rel" || fail "install failed"
expect_grep "^done	ok" "$root/$receipt"
expect_grep "could not be signed" "$case_dir/out"
expect_eq "$(count "(fake) mount" "$case_dir/out")" 0 "not mounted"
expect_absent "$sv/$SA"
safari_ok
ok

# ---------- 6. the mounted volume is not this macOS / cannot be mounted: nothing changed ----------
fixture wrong_volume
AUTH=disabled
$PB -c "Set :ProductVersion 15.0" "$sv/System/Library/CoreServices/SystemVersion.plist"
run install "$efi" "$rel" || fail "install failed"
expect_grep "not this Mac's writable macOS system volume" "$case_dir/out"
expect_absent "$sv/$SA"; expect_eq "$(blesses)" 0 "no snapshot"
expect_grep "^done	ok" "$root/$receipt"
ok
fixture no_mount
AUTH=disabled; SYSVOL="$case_dir/missing"
run install "$efi" "$rel" || fail "install failed"
expect_grep "could not be mounted" "$case_dir/out"
expect_eq "$(blesses)" 0 "no snapshot"
expect_grep "^done	ok" "$root/$receipt"
ok

# ---------- 7. uninstall of an install made before rc7l (Safari's copies on the system volume, linked there) / partly missing copies ----------
fixture pre_rc7l
AUTH=disabled
run install "$efi" "$rel" || fail "install failed"
for b in Navi48Metal:G:REAL:SM Navi48VADriver:V:VREAL:SV; do   # what an rc6/rc7k install left: system copies + links to them + flags
  eval "g=\$$(echo "$b" | cut -d: -f2) r=\$$(echo "$b" | cut -d: -f3) p=\$$(echo "$b" | cut -d: -f4)"
  rm -f "$g"; mv "$r" "$g"; cp -R "$g" "$sv/$p"; mv "$g" "$r"; ln -s "$sv/$p" "$g"
  printf 'sysvol-file\t/%s\n' "$p" >> "$root/$receipt"
done
rm -rf "${root:?}/$SD"; : > "$NB/metal-system-link"; : > "$NB/vadriver-system-link"
boot_guard                                                # the first start after the update to rc7l: both links move to the second name
safari_ok
expect_eq "$(count "made again" "$case_dir/guard.log")" 2 "both moved"
rm -rf "${sv:?}/$SA"                                     # gone (e.g. removed by hand)
b=$(blesses)
run uninstall || fail "uninstall failed"
expect_grep "is already gone" "$case_dir/out"
expect_absent "$sv/$SM"; expect_absent "$sv/$SV"; expect_absent "$G"; expect_absent "$V"; expect_absent "$root/$SD"
expect_eq "$(blesses)" $((b + 1)) "one snapshot for what was there"
ok
fixture all_gone
AUTH=disabled
run install "$efi" "$rel" || fail "install failed"
rm -rf "${sv:?}/$SA"                                     # a macOS update replaced the system volume, no restart since
b=$(blesses)
run uninstall || fail "uninstall failed"
expect_grep "nothing to remove" "$case_dir/out"
expect_eq "$(blesses)" "$b" "no snapshot when nothing is there"
expect_absent "$G"; expect_absent "$REAL"; expect_absent "$V"; expect_absent "$VREAL"; expect_absent "$root/$SD"
ok

# ---------- 8. uninstall after authenticated root was turned on again: the rest is removed, the copy is listed, removed later ----------
fixture authroot_later
AUTH=disabled
run install "$efi" "$rel" || fail "install failed"
AUTH=enabled
run uninstall || fail "uninstall failed"
expect_absent "$root/$receipt"; expect_absent "$G"; expect_absent "$root/$SD"
expect_dir "$sv/$SA"
lo="$root/Library/Application Support/RDNA4/system-leftovers.txt"
expect_eq "$(count "^sysvol-file" "$lo")" 1 "leftover listed"
expect_grep "WARNING: the system-volume copies could not be removed" "$case_dir/out"
AUTH=disabled
run system-video-remove || fail "later removal failed"
expect_absent "$sv/$SA"; expect_absent "$lo"
ok

# ---------- 9. the system-video command alone refuses without an installer receipt ----------
fixture no_receipt
AUTH=disabled
if run system-video "$rel"; then fail "system-video ran without a receipt"; fi
expect_absent "$sv/$SA"
ok

# ---------- 10. the guard alone. Switched off: the pre-rc7l rules (hand-made links without the flags, as on the reference machine, a
# missing target, a half-made link, the two bundles independent of each other). On: every link moves to the second name; nbguard calls it ----------
fixture guard_only
mkdir -p "$NB" "$root/Library/GPUBundles"
bundle "$REAL" Navi48Metal 237 metal-237
bundle "$VREAL" Navi48VADriver 512 va-512
cp -R "$REAL" "$sv/$SM"; cp -R "$VREAL" "$sv/$SV"
ln -s "$sv/$SM" "$G"; ln -s "$sv/$SV" "$V"
cp "$NBDIR/gpubundle-links.sh" "$NB/"
: > "$NB/no-safari-gpu"
boot_guard; boot_guard
expect_link "$G"; expect_eq "$(count "guard: Metal link" "$case_dir/guard.log")" 1 "hand-made matching Metal link: kept, logged once"
expect_link "$V"; expect_eq "$(count "guard: Video driver link" "$case_dir/guard.log")" 1 "hand-made matching video driver link: kept, logged once"
rm -rf "${sv:?}/$SM"
boot_guard
expect_dir "$G"; expect_absent "$REAL"; expect_link "$V"
rm -rf "${sv:?}/$SV"
boot_guard
expect_dir "$V"; expect_absent "$VREAL"
mv "$G" "$REAL"; mv "$V" "$VREAL"                       # a start that stopped between the two steps
boot_guard
expect_dir "$G"; expect_dir "$V"; expect_eq "$(count "put back" "$case_dir/guard.log")" 2 "both real folders put back"
# no flag: a matching system copy is never linked by itself
cp -R "$G" "$sv/$SM"; cp -R "$V" "$sv/$SV"
boot_guard
expect_dir "$G"; expect_dir "$V"; expect_absent "$root/$SD"
# a flag for one bundle only links that one
: > "$NB/vadriver-system-link"
boot_guard
expect_dir "$G"; expect_link "$V"; expect_eq "$(readlink "$V")" "$sv/$SV" "switched off: the old system copy"
ok
rm -f "$NB/no-safari-gpu"
cp "$NBDIR/nbguard.sh" "$NB/"
N48G_WAIT1=0 N48G_NVRAM=/usr/bin/true N48G_IOREG=/usr/bin/true N48G_SLEEP=/usr/bin/true N48G_SYSCTL=/usr/bin/true \
  N48G_GPUB="$root/Library/GPUBundles" N48G_SYSEXT="$sv/System/Library/Extensions" N48G_DATA="$root/$SD" N48G_DIR="$NB" N48G_LOG="$case_dir/guard.log" \
  /bin/sh "$NB/nbguard.sh"
safari_ok
ok

# ---------- 11. (0.1.92, not system video: this file has the fake install) the user's application lists survive uninstall -> install ----------
fixture user_apps
A="$root/usr/local/navi48/apps"; UA="$root/Library/Application Support/RDNA4/user-apps"
mkdir -p "$P/navi48/apps"
printf '# apps2: shipped list\nChess\nMaps\n  Preview  \ncom.apple.WebKit.GPU\n' > "$P/navi48/apps/allow.txt"
printf '# apps2: names the automatic discovery must not add\n' > "$P/navi48/apps/exclude.txt"
run install "$efi" "$rel" || fail "first install failed"
expect_absent "$UA"; expect_nogrep "^user-apps" "$root/$receipt"
cmp -s "$A/allow.txt" "$P/navi48/apps/allow.txt" || fail "first install changed the shipped allow.txt"
# what apps2.py --allow / --deny leave behind: own names first, a shipped name denied, a discovered one denied
printf '# apps2: edited\nUAD Console\nUA Mixer Helper\nChess\nPreview\ncom.apple.WebKit.GPU\n' > "$A/allow.txt"
printf '# apps2: denied\nMaps\nDoYourCloneLoader\n' > "$A/exclude.txt"
run uninstall || fail "uninstall failed"
expect_absent "$root/usr/local/navi48"; expect_absent "$root/$receipt"
expect_grep "UAD Console" "$UA/allow.txt"; expect_grep "DoYourCloneLoader" "$UA/exclude.txt"
expect_grep "kept your application list allow.txt" "$case_dir/out"
ok
# a new release adds a name; the plan says the lists come back; install merges them
printf 'Photo Booth\n' >> "$P/navi48/apps/allow.txt"
plan || fail "plan failed"
expect_grep "your application lists from the last uninstall" "$case_dir/plan"
run install "$efi" "$rel" || fail "second install failed"
expect_eq "$(grep -v '^#' "$A/allow.txt" | tr '\n' '|')" "UAD Console|UA Mixer Helper|Chess|  Preview  |com.apple.WebKit.GPU|Photo Booth|" \
  "merged allow.txt: own names first, the denied shipped name (Maps) left out, the new shipped name kept"
expect_eq "$(head -1 "$A/allow.txt")" "# apps2: shipped list" "the new list's header stays on top"
cmp -s "$A/exclude.txt" "$UA/exclude.txt" || fail "exclude.txt not restored"
expect_grep "^user-apps	" "$root/$receipt"
expect_grep "2 of your own name(s) merged back" "$case_dir/out"
ok
# the saved copies stay for another round, and a second uninstall -> install gives the same lists (no duplicates)
cp "$A/allow.txt" "$case_dir/allow.1"
run uninstall || fail "second uninstall failed"
expect_grep "UAD Console" "$UA/allow.txt"
run install "$efi" "$rel" || fail "third install failed"
cmp -s "$A/allow.txt" "$case_dir/allow.1" || fail "a second round changed allow.txt: $(cat "$A/allow.txt" | tr '\n' '|')"
ok
# saved lists without an exclude.txt: the shipped exclude.txt stays, nothing is left out of allow.txt
run uninstall || fail "third uninstall failed"
rm -f "$UA/exclude.txt"
run install "$efi" "$rel" || fail "install without a saved exclude.txt failed"
cmp -s "$A/exclude.txt" "$P/navi48/apps/exclude.txt" || fail "shipped exclude.txt replaced"
expect_eq "$(grep -v '^#' "$A/allow.txt" | tr '\n' '|')" "UAD Console|UA Mixer Helper|Chess|Maps|  Preview  |com.apple.WebKit.GPU|Photo Booth|" "merge without exclude.txt"
ok
# a payload without the apps service: the saved lists wait, nothing breaks
run uninstall || fail "fourth uninstall failed"
rm -rf "$P/navi48/apps"
run install "$efi" "$rel" || fail "install without the apps service failed"
expect_absent "$A"; expect_grep "UAD Console" "$UA/allow.txt"
ok

# ---------- 12. rc6b: Booter -> Quirks -> ResizeAppleGpuBars 0 -> 10, back to 0 on uninstall; 10 and a missing Booter left alone ----------
fixture rebar_zero
c="$efi/EFI/OC/config.plist"
$PB -c "Add :Booter dict" "$c"; $PB -c "Add :Booter:Quirks dict" "$c"; $PB -c "Add :Booter:Quirks:ResizeAppleGpuBars integer 0" "$c"
plan || fail "plan failed"
expect_grep "ResizeAppleGpuBars: 0 -> 10" "$case_dir/plan"
expect_eq "$($PB -c "Print :Booter:Quirks:ResizeAppleGpuBars" "$c")" 0 "plan changes nothing"
run install "$efi" "$rel" || fail "install failed"
expect_eq "$($PB -c "Print :Booter:Quirks:ResizeAppleGpuBars" "$c")" 10 "installed value"
expect_grep "^config-rebar-before	0" "$root/$receipt"
run uninstall || fail "uninstall failed"
expect_eq "$($PB -c "Print :Booter:Quirks:ResizeAppleGpuBars" "$c")" 0 "uninstall puts 0 back"
ok
fixture rebar_ten
c="$efi/EFI/OC/config.plist"
$PB -c "Add :Booter dict" "$c"; $PB -c "Add :Booter:Quirks dict" "$c"; $PB -c "Add :Booter:Quirks:ResizeAppleGpuBars integer 10" "$c"
plan || fail "plan failed"
expect_nogrep "ResizeAppleGpuBars" "$case_dir/plan"
run install "$efi" "$rel" || fail "install failed"
expect_nogrep "^config-rebar-before" "$root/$receipt"
expect_eq "$($PB -c "Print :Booter:Quirks:ResizeAppleGpuBars" "$c")" 10 "10 stays"
run uninstall || fail "uninstall failed"
ok
fixture rebar_nobooter
c="$efi/EFI/OC/config.plist"
plan || fail "plan failed"
expect_nogrep "ResizeAppleGpuBars:" "$case_dir/plan"
run install "$efi" "$rel" || fail "install failed"
expect_grep "^done	ok" "$root/$receipt"
expect_grep "ResizeAppleGpuBars could not be set" "$case_dir/out"
$PB -c "Print :Booter" "$c" >/dev/null 2>&1 && fail "a Booter section was invented"
run uninstall || fail "uninstall failed"
ok

echo "system video tests: $TESTS passed"
