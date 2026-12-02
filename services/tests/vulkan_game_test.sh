#!/bin/bash
# vulkan_game_test.sh: rdna4-vk-game.sh on fake games (no real driver, no real game): Steam layout + data next to the .app,
# a game without the Vulkan loader, a copy of a copy, remove, list, replace/restore in place. Nothing outside a temp folder is touched.
set -u
T="$(mktemp -d)"; trap 'rm -rf "$T"' EXIT
TOOL="$(cd "$(dirname "$0")/../navi48/vulkan" && pwd)/rdna4-vk-game.sh"
export RDNA4_VK_DIR="$T/vk" RDNA4_VK_OUT="$T/out"
pass=0; fail=0
ok() { if eval "$2"; then pass=$((pass+1)); else fail=$((fail+1)); echo "FAIL: $1"; fi; }
mkdir -p "$T/vk"; echo dylib > "$T/vk/libvulkan_radeon.dylib"; echo '{"ICD":{"library_path":"X"}}' > "$T/vk/rdna4_radv_icd.json"
mkgame() {   # $1 dir $2 name $3 with-icd(1/0)
  local A="$1/$2.app"; mkdir -p "$A/Contents/MacOS" "$A/Contents/Frameworks"
  printf '#!/bin/sh\n' > "$A/Contents/MacOS/game"; chmod +x "$A/Contents/MacOS/game"
  /usr/libexec/PlistBuddy -c "Add :CFBundleExecutable string game" -c "Add :CFBundleIdentifier string com.test.$3" "$A/Contents/Info.plist" >/dev/null
  if [ "$3" = 1 ]; then mkdir -p "$A/Contents/Resources/vulkan/icd.d"; echo '{"ICD":{"library_path":"libMoltenVK.dylib"}}' > "$A/Contents/Resources/vulkan/icd.d/MoltenVK_icd.json"; fi
}
S="$T/steam/steamapps"; mkdir -p "$S/common/Fake Truck"; printf '"AppState"\n{\n\t"appid"\t\t"424242"\n\t"installdir"\t\t"Fake Truck"\n}\n' > "$S/appmanifest_424242.acf"
mkgame "$S/common/Fake Truck" "Fake Truck" 1; echo data > "$S/common/Fake Truck/base.scs"
orig_sum=$(find "$S" -type f -exec md5 -q {} \; | sort | md5 -q)
out=$("$TOOL" make "$S/common/Fake Truck/Fake Truck.app" 2>&1); rc=$?
C="$T/out/Fake Truck/Fake Truck (RDNA4 Vulkan).app"; I="$C/Contents/Info.plist"
ok "make succeeds" '[ $rc = 0 ]'
ok "steam app id found" 'echo "$out" | grep -q "Steam app 424242"'
ok "copy exists" '[ -d "$C" ]'
ok "data next to the app is a symlink" '[ -L "$T/out/Fake Truck/base.scs" ]'
ok "icd json points at our driver" 'cmp -s "$C/Contents/Resources/vulkan/icd.d/MoltenVK_icd.json" "$T/vk/rdna4_radv_icd.json"'
ok "LSEnvironment VK_DRIVER_FILES" '[ "$(/usr/libexec/PlistBuddy -c "Print :LSEnvironment:VK_DRIVER_FILES" "$I")" = "$T/vk/rdna4_radv_icd.json" ]'
ok "LSEnvironment SteamAppId" '[ "$(/usr/libexec/PlistBuddy -c "Print :LSEnvironment:SteamAppId" "$I")" = 424242 ]'
ok "executable unchanged (process name kept)" '[ "$(/usr/libexec/PlistBuddy -c "Print :CFBundleExecutable" "$I")" = game ]'
ok "bundle id changed" '[ "$(/usr/libexec/PlistBuddy -c "Print :CFBundleIdentifier" "$I")" = com.test.1.rdna4vulkan ]'
ok "steam_appid.txt" '[ "$(cat "$C/Contents/MacOS/steam_appid.txt")" = 424242 ]'
ok "game files unchanged" '[ "$(find "$S" -type f -exec md5 -q {} \; | sort | md5 -q)" = "$orig_sum" ]'
ok "list shows it" '"$TOOL" list | grep -q "^copy: Fake Truck: "'
ok "copy of a copy refused" '! "$TOOL" make "$C" >/dev/null 2>&1'
ok "make again replaces" '"$TOOL" make "$S/common/Fake Truck/Fake Truck.app" >/dev/null 2>&1 && [ -d "$C" ]'
mkgame "$T/apps" "NoLoader" 0
ok "game without the Vulkan loader refused" '! "$TOOL" make "$T/apps/NoLoader.app" >/dev/null 2>&1 && [ ! -d "$T/out/NoLoader" ]'
ok "remove" '"$TOOL" remove "$S/common/Fake Truck/Fake Truck.app" >/dev/null 2>&1 && [ ! -e "$T/out/Fake Truck" ]'
# replace / restore: the game's own .app becomes the RDNA4 Vulkan one, the original goes to the backup folder
G="$S/common/Fake Truck/Fake Truck.app"; BK="$T/out/Original apps (backup)/Fake Truck.app"
app_sum=$(find "$G" -type f -exec md5 -q {} \; | sort | md5 -q)
data_sum=$(md5 -q "$S/common/Fake Truck/base.scs")
out=$("$TOOL" replace "$G" 2>&1); rc=$?
ok "replace succeeds" '[ $rc = 0 ]'
ok "replace: marker in the game's .app" '[ -f "$G/Contents/Resources/rdna4-vulkan.txt" ]'
ok "replace: icd json -> our driver" 'cmp -s "$G/Contents/Resources/vulkan/icd.d/MoltenVK_icd.json" "$T/vk/rdna4_radv_icd.json"'
ok "replace: bundle id kept" '[ "$(/usr/libexec/PlistBuddy -c "Print :CFBundleIdentifier" "$G/Contents/Info.plist")" = com.test.1 ]'
ok "replace: original in backup, unchanged" '[ "$(find "$BK" -type f -exec md5 -q {} \; | sort | md5 -q)" = "$app_sum" ]'
ok "replace: data untouched" '[ "$(md5 -q "$S/common/Fake Truck/base.scs")" = "$data_sum" ]'
ok "replace: no temp app left" '[ -z "$(ls -a "$S/common/Fake Truck" | grep rdna4)" ]'
ok "replace twice is a no-op" '"$TOOL" replace "$G" 2>&1 | grep -q already'
ok "list shows replaced" '"$TOOL" list | grep -q "^replaced: $G"'
ok "restore succeeds" '"$TOOL" restore "$G" >/dev/null 2>&1'
ok "restore: original back, identical" '[ "$(find "$G" -type f -exec md5 -q {} \; | sort | md5 -q)" = "$app_sum" ] && [ ! -e "$BK" ]'
ok "restore on the original refused" '! "$TOOL" restore "$G" >/dev/null 2>&1'
"$TOOL" replace "$G" >/dev/null 2>&1; rm -rf "$BK"
ok "restore without backup refused, app kept" '! "$TOOL" restore "$G" >/dev/null 2>&1 && [ -f "$G/Contents/Resources/rdna4-vulkan.txt" ]'
mkgame "$T/apps2" "LoaderOnly" 0; echo lib > "$T/apps2/LoaderOnly.app/Contents/Frameworks/libvulkan.1.dylib"
ok "replace: loader-only game gets an icd.d" '"$TOOL" replace "$T/apps2/LoaderOnly.app" >/dev/null 2>&1 && [ -f "$T/apps2/LoaderOnly.app/Contents/Resources/vulkan/icd.d/rdna4_radv_icd.json" ]'
ok "replace: game without the loader refused" '! "$TOOL" replace "$T/apps/NoLoader.app" >/dev/null 2>&1'
# scan / replace-all over a fake Steam (default library + a second one from libraryfolders.vdf)
export RDNA4_STEAM_DIR="$T/steam"
L2="$T/lib2"; mkdir -p "$L2/steamapps/common/Game B/sub" "$L2/steamapps/common/Plain"
printf '"libraryfolders"\n{\n\t"0"\n\t{\n\t\t"path"\t\t"%s"\n\t}\n\t"1"\n\t{\n\t\t"path"\t\t"%s"\n\t}\n}\n' "$T/steam" "$L2" > "$S/libraryfolders.vdf"
mkgame "$L2/steamapps/common/Game B/sub" "Game B" 1; mkgame "$L2/steamapps/common/Plain" "Plain" 0
sc="$("$TOOL" scan)"
ok "scan finds games in both libraries" 'echo "$sc" | grep -qx "$G" && echo "$sc" | grep -qx "$L2/steamapps/common/Game B/sub/Game B.app"'
ok "scan skips games without the loader" '! echo "$sc" | grep -q Plain'
ok "replace-all" '"$TOOL" replace-all >/dev/null 2>&1 && [ -f "$L2/steamapps/common/Game B/sub/Game B.app/Contents/Resources/rdna4-vulkan.txt" ] && [ ! -e "$L2/steamapps/common/Plain/Plain.app/Contents/Resources/rdna4-vulkan.txt" ]'
ok "replace-all twice is fine" '"$TOOL" replace-all >/dev/null 2>&1'
rm -f "$T/vk/libvulkan_radeon.dylib"
ok "no driver installed refused" '! "$TOOL" make "$S/common/Fake Truck/Fake Truck.app" >/dev/null 2>&1'
echo "vulkan_game_test: $pass passed, $fail failed"; [ $fail = 0 ]
