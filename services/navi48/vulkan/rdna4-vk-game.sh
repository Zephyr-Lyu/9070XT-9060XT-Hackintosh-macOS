#!/bin/bash
# rdna4-vk-game.sh: make a copy of a Vulkan game that draws with RDNA4's own Vulkan driver (RADV) instead of MoltenVK.
#
#   rdna4-vk-game.sh make   "/path/to/Game.app"   -> ~/Applications/RDNA4 Vulkan/<Game>/<Game> (RDNA4 Vulkan).app
#   rdna4-vk-game.sh remove "/path/to/Game.app"   -> deletes that copy (the game itself is never touched)
#   rdna4-vk-game.sh replace "/path/to/Game.app"   -> the game's own .app becomes the RDNA4 Vulkan one (Steam's Play starts it);
#                                                     the original .app is moved to ~/Applications/RDNA4 Vulkan/Original apps (backup)
#   rdna4-vk-game.sh restore "/path/to/Game.app"   -> puts the original .app back
#   rdna4-vk-game.sh scan                -> every game in the Steam libraries that loads Vulkan through the loader (one .app per line)
#   rdna4-vk-game.sh replace-all         -> "replace" for each of them
#   rdna4-vk-game.sh list
#
# The game's own files are never changed. The copy:
#  * is an APFS clone of the game's .app (no extra disk space on the same volume); every other file of the game's folder is a symlink,
#  * has every Vulkan driver description (Contents/Resources/vulkan/icd.d/*.json) pointed at /usr/local/navi48/vulkan/libvulkan_radeon.dylib,
#  * gets VK_DRIVER_FILES and, for a Steam game, SteamAppId through its Info.plist (LSEnvironment; Steam then does not start the original),
#  * is signed ad hoc (the game's hardened runtime would refuse a driver it did not ship).
# The game keeps its process name, so the RDNA4 application list that admits it to the card still applies.
# A game update in Steam does not reach the copy: run "make" again. Steam must be running for a Steam game.
# "replace" changes only the game's .app (game data and saves are never touched); a Steam update or "Verify integrity"
# brings the original .app back: run "replace" again then.
set -u
VK_DIR="${RDNA4_VK_DIR:-/usr/local/navi48/vulkan}"
LIB="$VK_DIR/libvulkan_radeon.dylib"
ICD="$VK_DIR/rdna4_radv_icd.json"
OUT_ROOT="${RDNA4_VK_OUT:-$HOME/Applications/RDNA4 Vulkan}"
PB=/usr/libexec/PlistBuddy
say() { printf '%s\n' "$*"; }
die() { printf 'ERROR: %s\n' "$*" >&2; exit 1; }

game_info() {   # $1 = game .app -> APP GAME_DIR NAME EXE APPID
  APP="${1%/}"
  [ -d "$APP/Contents/MacOS" ] || die "not an application: $APP"
  case "$APP" in "$OUT_ROOT"/*) die "this is already an RDNA4 Vulkan copy";; esac
  GAME_DIR="$(cd "$(dirname "$APP")" && pwd -P)"
  NAME="$(basename "$APP" .app)"
  EXE="$($PB -c 'Print :CFBundleExecutable' "$APP/Contents/Info.plist" 2>/dev/null)"
  [ -n "$EXE" ] && [ -f "$APP/Contents/MacOS/$EXE" ] || die "no executable in $APP"
  APPID=""
  local d="$GAME_DIR" lib inst f
  while [ "$d" != "/" ]; do   # .../steamapps/common/<installdir>/...
    if [ "$(basename "$(dirname "$d")")" = common ] && [ "$(basename "$(dirname "$(dirname "$d")")")" = steamapps ]; then
      lib="$(dirname "$(dirname "$d")")"; inst="$(basename "$d")"
      for f in "$lib"/appmanifest_*.acf; do
        [ -f "$f" ] || continue
        if grep -q "\"installdir\"[[:space:]]*\"$inst\"" "$f"; then APPID="$(basename "$f" .acf)"; APPID="${APPID#appmanifest_}"; break; fi
      done
      GAME_ROOT="$d"; break
    fi
    d="$(dirname "$d")"
  done
  DEST="$OUT_ROOT/$NAME"
  BKDIR="$OUT_ROOT/Original apps (backup)"
  BK="$BKDIR/$NAME.app"
  MARK="Contents/Resources/rdna4-vulkan.txt"
  COPY="$DEST/$NAME (RDNA4 Vulkan).app"
}

cmd_make() {
  game_info "$1"
  [ -f "$LIB" ] && [ -f "$ICD" ] || die "the RDNA4 Vulkan driver is not installed ($LIB)"
  local icds; icds="$(ls "$APP/Contents/Resources/vulkan/icd.d/"*.json 2>/dev/null)"
  if [ -z "$icds" ] && [ ! -f "$APP/Contents/Frameworks/libvulkan.1.dylib" ]; then
    die "$NAME does not load Vulkan through the Vulkan loader (no vulkan/icd.d, no libvulkan.1.dylib): it cannot use another driver"
  fi
  say "game: $APP${APPID:+ (Steam app $APPID)}"
  rm -rf "$DEST"; mkdir -p "$DEST" || die "cannot create $DEST"
  # the game's folder: everything but the .app as symlinks (data files next to the .app, e.g. Euro Truck Simulator 2)
  local f b
  for f in "$GAME_DIR"/* "$GAME_DIR"/.[!.]*; do
    [ -e "$f" ] || continue
    b="$(basename "$f")"; [ "$b" = "$(basename "$APP")" ] && continue
    ln -s "$f" "$DEST/$b"
  done
  if [ "$(stat -f %d "$GAME_DIR")" = "$(stat -f %d "$DEST")" ]; then cp -cR "$APP" "$COPY" || die "clone failed"
  else say "note: the game is on another volume: the .app is copied, not cloned ($(du -sh "$APP" | cut -f1))"; cp -R "$APP" "$COPY" || die "copy failed"; fi
  # driver descriptions inside the copy -> our driver
  for f in "$COPY/Contents/Resources/vulkan/icd.d/"*.json; do
    [ -f "$f" ] || continue
    cp "$ICD" "$f"
  done
  # environment through Launch Services (Info.plist LSEnvironment): the game's own executable stays the main one (a shell launcher
  # as CFBundleExecutable made Launch Services give up on the game: error -600), so the process keeps the game's name
  local I="$COPY/Contents/Info.plist" id
  [ -n "$APPID" ] && printf '%s\n' "$APPID" > "$COPY/Contents/MacOS/steam_appid.txt"
  $PB -c "Delete :LSEnvironment" "$I" 2>/dev/null || true
  $PB -c "Add :LSEnvironment dict" -c "Add :LSEnvironment:VK_DRIVER_FILES string $ICD" "$I" || die "Info.plist edit failed"
  if [ -n "$APPID" ]; then $PB -c "Add :LSEnvironment:SteamAppId string $APPID" -c "Add :LSEnvironment:SteamGameId string $APPID" "$I"; fi
  id="$($PB -c 'Print :CFBundleIdentifier' "$I" 2>/dev/null)"
  $PB -c "Set :CFBundleIdentifier ${id:-game}.rdna4vulkan" "$I" 2>/dev/null || $PB -c "Add :CFBundleIdentifier string game.rdna4vulkan" "$I"
  # the Metal performance HUD (FPS) is a per-application preference: carry the original's over to the copy's new identifier
  if [ -n "$id" ] && [ "$(defaults read "$id" MetalForceHudEnabled 2>/dev/null)" = 1 ]; then
    defaults write "$id.rdna4vulkan" MetalForceHudEnabled -bool true 2>/dev/null && say "FPS display (Metal HUD) carried over from the original"
  fi
  $PB -c "Delete :CFBundleDisplayName" "$I" 2>/dev/null || true
  $PB -c "Set :CFBundleName $NAME (RDNA4 Vulkan)" "$I" 2>/dev/null || true
  xattr -dr com.apple.quarantine "$COPY" 2>/dev/null || true
  codesign --force --deep -s - "$COPY" >/dev/null 2>&1 || die "signing the copy failed"
  /System/Library/Frameworks/CoreServices.framework/Frameworks/LaunchServices.framework/Support/lsregister -f "$COPY" 2>/dev/null || true
  printf '%s\n' "$APP" > "$DEST/.rdna4-vk-source"
  say "made: $COPY"
  say "open it like any application${APPID:+ (Steam must be running)}; the original game still uses MoltenVK."
}

check_driver() {   # driver installed + the game loads Vulkan through the loader
  [ -f "$LIB" ] && [ -f "$ICD" ] || die "the RDNA4 Vulkan driver is not installed ($LIB)"
  if ! ls "$APP/Contents/Resources/vulkan/icd.d/"*.json >/dev/null 2>&1 && [ ! -f "$APP/Contents/Frameworks/libvulkan.1.dylib" ]; then
    die "$NAME does not load Vulkan through the Vulkan loader (no vulkan/icd.d, no libvulkan.1.dylib): it cannot use another driver"
  fi
}

cmd_replace() {
  game_info "$1"
  if [ -f "$APP/$MARK" ]; then say "$NAME already starts with the RDNA4 Vulkan driver (original: $BK)"; return 0; fi
  check_driver
  say "game: $APP${APPID:+ (Steam app $APPID)}"
  [ -w "$GAME_DIR" ] || die "cannot write to $GAME_DIR"
  local NEW="$GAME_DIR/.$NAME.rdna4-new.app" f I="$GAME_DIR/.$NAME.rdna4-new.app/Contents/Info.plist"
  rm -rf "$NEW"
  cp -cR "$APP" "$NEW" 2>/dev/null || cp -R "$APP" "$NEW" || die "copy failed"
  # every driver description inside the bundle -> our driver (the loader looks in the bundle's own icd.d first;
  # games like Euro Truck Simulator 2 point VK_DRIVER_FILES at it themselves)
  mkdir -p "$NEW/Contents/Resources/vulkan/icd.d"
  if ls "$NEW/Contents/Resources/vulkan/icd.d/"*.json >/dev/null 2>&1; then
    for f in "$NEW/Contents/Resources/vulkan/icd.d/"*.json; do cp "$ICD" "$f"; done
  else cp "$ICD" "$NEW/Contents/Resources/vulkan/icd.d/rdna4_radv_icd.json"; fi
  # for a start through Launch Services as well (Finder, Steam); the bundle identifier stays, so preferences such as the FPS display stay
  $PB -c "Delete :LSEnvironment" "$I" 2>/dev/null || true
  $PB -c "Add :LSEnvironment dict" -c "Add :LSEnvironment:VK_DRIVER_FILES string $ICD" "$I" || { rm -rf "$NEW"; die "Info.plist edit failed"; }
  printf 'RDNA4 Vulkan driver (RADV) build of %s\noriginal: %s\n' "$NAME" "$BK" > "$NEW/$MARK"
  xattr -dr com.apple.quarantine "$NEW" 2>/dev/null || true
  codesign --force --deep -s - "$NEW" >/dev/null 2>&1 || { rm -rf "$NEW"; die "signing failed"; }
  mkdir -p "$BKDIR" || { rm -rf "$NEW"; die "cannot create $BKDIR"; }
  if [ -e "$BK" ]; then say "an older backup of $NAME is replaced by the current original"; rm -rf "$BK"; fi
  mv "$APP" "$BK" || { rm -rf "$NEW"; die "moving the original to the backup failed"; }
  printf '%s\n' "$APP" > "$BKDIR/$NAME.path"
  if ! mv "$NEW" "$APP"; then mv "$BK" "$APP"; rm -rf "$NEW"; die "putting the new .app in place failed (original restored)"; fi
  /System/Library/Frameworks/CoreServices.framework/Frameworks/LaunchServices.framework/Support/lsregister -f "$APP" 2>/dev/null || true
  say "done: $APP now starts with the RDNA4 Vulkan driver${APPID:+ (also from the Play button in Steam)}"
  say "original kept at: $BK"
}

cmd_restore() {
  game_info "$1"
  [ -f "$APP/$MARK" ] || die "$NAME is the original already (nothing to restore)"
  [ -d "$BK/Contents/MacOS" ] || die "the backup is missing ($BK): use Steam's \"Verify integrity of game files\" to get the original back"
  local OLD="$GAME_DIR/.$NAME.rdna4-old.app"
  rm -rf "$OLD"
  mv "$APP" "$OLD" || die "cannot move $APP"
  if ! mv "$BK" "$APP"; then mv "$OLD" "$APP"; die "putting the original back failed"; fi
  rm -rf "$OLD"; rm -f "$BKDIR/$NAME.path"
  /System/Library/Frameworks/CoreServices.framework/Frameworks/LaunchServices.framework/Support/lsregister -f "$APP" 2>/dev/null || true
  say "restored: $APP (MoltenVK again)"
}

steam_libraries() {   # every Steam library folder (steamapps/libraryfolders.vdf "path" entries + the default one)
  local st="${RDNA4_STEAM_DIR:-$HOME/Library/Application Support/Steam}" p
  { [ -d "$st/steamapps" ] && printf '%s\n' "$st"
    [ -f "$st/steamapps/libraryfolders.vdf" ] && sed -n 's/^[[:space:]]*"path"[[:space:]]*"\(.*\)"[[:space:]]*$/\1/p' "$st/steamapps/libraryfolders.vdf"
  } | awk '!seen[$0]++' | while IFS= read -r p; do [ -d "$p/steamapps/common" ] && printf '%s\n' "$p"; done
}

cmd_scan() {   # games that load Vulkan through the loader; an .app already replaced counts too
  local lib a
  steam_libraries | while IFS= read -r lib; do
    find "$lib/steamapps/common" -maxdepth 3 -type d -name '*.app' -prune 2>/dev/null | while IFS= read -r a; do
      if ls "$a/Contents/Resources/vulkan/icd.d/"*.json >/dev/null 2>&1 || [ -f "$a/Contents/Frameworks/libvulkan.1.dylib" ]; then
        [ -d "$a/Contents/MacOS" ] && printf '%s\n' "$a"
      fi
    done
  done
}

cmd_replace_all() {
  local a n=0 bad=0
  [ -f "$LIB" ] && [ -f "$ICD" ] || die "the RDNA4 Vulkan driver is not installed ($LIB)"
  while IFS= read -r a; do
    [ -n "$a" ] || continue
    n=$((n+1))
    ( cmd_replace "$a" ) || bad=$((bad+1))
  done <<EOF2
$(cmd_scan)
EOF2
  [ $n -gt 0 ] || say "no Vulkan game found in the Steam libraries"
  [ $bad = 0 ]
}

cmd_remove() {
  game_info "$1"
  [ -d "$DEST" ] || die "no RDNA4 Vulkan copy of $NAME"
  rm -rf "$DEST"; say "removed: $DEST"
}

cmd_list() {
  local d
  for d in "$OUT_ROOT"/*/; do [ -f "$d/.rdna4-vk-source" ] && say "copy: $(basename "$d"): $(cat "$d/.rdna4-vk-source")"; done
  for d in "$OUT_ROOT/Original apps (backup)"/*.path; do
    [ -f "$d" ] || continue
    if [ -f "$(cat "$d")/Contents/Resources/rdna4-vulkan.txt" ]; then say "replaced: $(cat "$d")"; else say "replaced, but the game is the original again (Steam update?): $(cat "$d")"; fi
  done
  return 0
}

case "${1:-}" in
  make) [ $# -eq 2 ] || die "usage: $0 make /path/to/Game.app"; cmd_make "$2" ;;
  remove) [ $# -eq 2 ] || die "usage: $0 remove /path/to/Game.app"; cmd_remove "$2" ;;
  replace) [ $# -eq 2 ] || die "usage: $0 replace /path/to/Game.app"; cmd_replace "$2" ;;
  restore) [ $# -eq 2 ] || die "usage: $0 restore /path/to/Game.app"; cmd_restore "$2" ;;
  scan) cmd_scan ;;
  replace-all) cmd_replace_all ;;
  list) cmd_list ;;
  *) sed -n '2,13p' "$0"; exit 2 ;;
esac
