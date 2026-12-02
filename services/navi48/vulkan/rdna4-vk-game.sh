#!/bin/bash
# rdna4-vk-game.sh: make a copy of a Vulkan game that draws with RDNA4's own Vulkan driver (RADV) instead of MoltenVK.
#
#   rdna4-vk-game.sh make   "/path/to/Game.app"   -> ~/Applications/RDNA4 Vulkan/<Game>/<Game> (RDNA4 Vulkan).app
#   rdna4-vk-game.sh remove "/path/to/Game.app"   -> deletes that copy (the game itself is never touched)
#   rdna4-vk-game.sh list
#
# The game's own files are never changed. The copy:
#  * is an APFS clone of the game's .app (no extra disk space on the same volume); every other file of the game's folder is a symlink,
#  * has every Vulkan driver description (Contents/Resources/vulkan/icd.d/*.json) pointed at /usr/local/navi48/vulkan/libvulkan_radeon.dylib,
#  * gets VK_DRIVER_FILES and, for a Steam game, SteamAppId through its Info.plist (LSEnvironment; Steam then does not start the original),
#  * is signed ad hoc (the game's hardened runtime would refuse a driver it did not ship).
# The game keeps its process name, so the RDNA4 application list that admits it to the card still applies.
# A game update in Steam does not reach the copy: run "make" again. Steam must be running for a Steam game.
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

cmd_remove() {
  game_info "$1"
  [ -d "$DEST" ] || die "no RDNA4 Vulkan copy of $NAME"
  rm -rf "$DEST"; say "removed: $DEST"
}

cmd_list() {
  local d
  for d in "$OUT_ROOT"/*/; do [ -f "$d/.rdna4-vk-source" ] && say "$(basename "$d"): $(cat "$d/.rdna4-vk-source")"; done
  return 0
}

case "${1:-}" in
  make) [ $# -eq 2 ] || die "usage: $0 make /path/to/Game.app"; cmd_make "$2" ;;
  remove) [ $# -eq 2 ] || die "usage: $0 remove /path/to/Game.app"; cmd_remove "$2" ;;
  list) cmd_list ;;
  *) sed -n '2,8p' "$0"; exit 2 ;;
esac
