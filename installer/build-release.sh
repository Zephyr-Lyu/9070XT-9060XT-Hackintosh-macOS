#!/bin/bash
# Assemble a release DMG from the previous release's tree and freshly built components.
#
#   installer/build-release.sh --base "<previous release folder>" --version 0.1.3 --out <dir> \
#       [--swap <payload path>=<built component>]... [--file <payload path>=<file>]...
#       [--installer-file <name>=<file>]...
#
#   --base     the unpacked folder of the previous release DMG ("RDNA4 0.1.2": Install / Report / Uninstall apps,
#              READ FIRST.txt, README.txt, LICENSES, Tools)
#   --swap     replace a bundle in the installer payload, e.g.
#              --swap EFI-Kexts/Navi48Bringup.kext=kernel/navi48-bringup/build/Navi48Bringup.kext
#              --swap EFI-Kexts/SMCNavi48GPU.kext=tools/smcnavi48gpu/build/SMCNavi48GPU.kext can also add this plugin.
#              The component must carry a valid code signature (ad-hoc is fine); its CFBundleVersion is printed.
#   --file     replace a single payload file, e.g. --file navi48/desktop/startup.py=services/navi48/desktop/startup.py
#   --installer-file  replace one of the installer's own scripts, in EVERY applet of the release that carries a copy, e.g.
#              --installer-file n48-install-root.sh=installer/n48-install-root.sh
#              (without this a fix in the installer script never reached a release: the scripts came from the base release)
#   --applet   compile one of the release's applets again from its source, e.g.
#              --applet "RDNA4 Install.app=installer/apps/install.applescript"
#              (the applets came from the base release too: a change in installer/apps/*.applescript reached nobody without this)
#   --readfirst  a new READ FIRST.txt for the DMG (default: keep the base release's)
#   --out      where the new release folder, the DMG and SHA256SUMS-<version>.txt go (must not exist yet)
#
# What it does, in order (every step stops the build on failure):
#   1. copies the base tree to <out>/pub/RDNA4 <version> (ditto, .DS_Store removed)
#   2. applies every --swap / --file and checks each copied bundle's signature
#   3. sets the version on line 1 of README.txt and puts --readfirst in place
#   4. rewrites the installer's SHA256SUMS (every payload file; the installer refuses a file that is missing or changed)
#   5. ad-hoc signs RDNA4 Install.app again and verifies it
#   6. makes RDNA4-macOS-<version>.dmg (HFS+, UDZO) and its SHA256SUMS-<version>.txt
#
# Nothing is uploaded. See docs/RELEASE.md for where every payload file comes from and how to check a release.
set -euo pipefail
die() { echo "build-release: $*" >&2; exit 1; }

BASE= VER= OUT= READFIRST=; SWAPS=(); FILES=(); IFILES=(); APPLETS=()
while [ $# -gt 0 ]; do
  case "$1" in
    --base) BASE=${2:?}; shift 2 ;;
    --version) VER=${2:?}; shift 2 ;;
    --out) OUT=${2:?}; shift 2 ;;
    --swap) SWAPS+=("${2:?}"); shift 2 ;;
    --file) FILES+=("${2:?}"); shift 2 ;;
    --installer-file) IFILES+=("${2:?}"); shift 2 ;;
    --applet) APPLETS+=("${2:?}"); shift 2 ;;
    --readfirst) READFIRST=${2:?}; shift 2 ;;
    *) die "unknown argument: $1 (see the comment at the top)" ;;
  esac
done
[ -n "$BASE" ] && [ -n "$VER" ] && [ -n "$OUT" ] || die "--base, --version and --out are required"
[[ "$VER" =~ ^[0-9]+\.[0-9]+\.[0-9]+(-[A-Za-z0-9.]+)?$ ]] || die "version '$VER' is not like 0.1.3"
[ -d "$BASE/RDNA4 Install.app" ] || die "$BASE does not look like a release folder (no RDNA4 Install.app)"
[ ! -e "$OUT" ] || die "$OUT exists; choose a new folder"
case "$OUT" in /*) ;; *) OUT="$PWD/$OUT" ;; esac   # the file list below is written from inside the installer folder

DST="$OUT/pub/RDNA4 $VER"
I="$DST/RDNA4 Install.app/Contents/Resources/Installer"
mkdir -p "$OUT/pub" "$OUT/rel"
/usr/bin/ditto "$BASE" "$DST"
find "$DST" -name .DS_Store -delete
[ -d "$I/payload" ] || die "no installer payload in the base release"

for s in ${SWAPS[@]+"${SWAPS[@]}"}; do
  rel=${s%%=*}; src=${s#*=}
  [ -d "$src" ] || die "--swap $rel: $src is not a bundle folder"
  [ -e "$I/payload/$rel" ] || [ "$rel" = EFI-Kexts/SMCNavi48GPU.kext ] || die "--swap $rel: the base payload has no such bundle"
  /usr/bin/codesign --verify --strict "$src" || die "--swap $rel: $src has no valid signature"
  rm -rf "${I:?}/payload/${rel:?}"
  /usr/bin/ditto "$src" "$I/payload/$rel"
  /usr/bin/codesign --verify --strict "$I/payload/$rel" || die "--swap $rel: the copy does not verify"
  echo "swapped $rel ($(/usr/bin/plutil -extract CFBundleVersion raw "$I/payload/$rel/Contents/Info.plist" 2>/dev/null || echo '?'))"
done
for s in ${FILES[@]+"${FILES[@]}"}; do
  rel=${s%%=*}; src=${s#*=}
  [ -f "$src" ] || die "--file $rel: $src is not a file"
  [ -f "$I/payload/$rel" ] || die "--file $rel: the base payload has no such file"
  mode=$(stat -f %Lp "$I/payload/$rel")
  cp "$src" "$I/payload/$rel"; chmod "$mode" "$I/payload/$rel"
  echo "replaced $rel ($(/usr/bin/shasum -a 256 "$I/payload/$rel" | cut -c1-12))"
done
# Every applet of a release carries its OWN copy of the scripts it runs (RDNA4 Uninstall, Report and Settings each hold an
# n48-install-root.sh, on the DMG and again inside RDNA4 Install.app, from where they are installed to /Applications/RDNA4).
# Up to 0.1.7-deneme3 only RDNA4 Install.app's copy was replaced: Uninstall kept running the base release's script, so no fix
# to uninstall ever shipped. Every copy is replaced, and each applet that changed is signed again (RESIGN).
RESIGN="$OUT/resign.list"; : > "$RESIGN"
app_of() { p=$1; while [ "$p" != "$DST" ] && [ "$p" != / ]; do case "$p" in *.app) printf '%s\n' "$p"; return 0 ;; esac; p=$(dirname "$p"); done; return 1; }
for s in ${IFILES[@]+"${IFILES[@]}"}; do
  rel=${s%%=*}; src=${s#*=}
  [ -f "$src" ] || die "--installer-file $rel: $src is not a file"
  case "$rel" in */*|.*) die "--installer-file $rel: only a file directly in the installer folder" ;; esac
  [ -f "$I/$rel" ] || die "--installer-file $rel: the base installer has no such file"
  n=0
  while IFS= read -r copy; do
    mode=$(stat -f %Lp "$copy"); cp "$src" "$copy"; chmod "$mode" "$copy"; n=$((n + 1))
    app_of "$copy" >> "$RESIGN"
  done < <(find "$DST" -type f -path "*/Contents/Resources/Installer/$rel")
  left=$(find "$DST" -type f -name "$rel" ! -path "*/payload/*" -exec sh -c 'cmp -s "$1" "$2" || echo "$2"' _ "$src" {} \; | head -3)
  [ -z "$left" ] || die "--installer-file $rel: a copy was not replaced: $left"
  echo "replaced installer file $rel in $n places ($(/usr/bin/shasum -a 256 "$I/$rel" | cut -c1-12))"
done
for s in ${APPLETS[@]+"${APPLETS[@]}"}; do
  app=${s%%=*}; src=${s#*=}
  [ -f "$src" ] || die "--applet $app: $src is not a file"
  case "$app" in */*|.*) die "--applet $app: only an application directly in the release folder" ;; esac
  /usr/bin/osacompile -o "$OUT/applet.scpt" "$src" || die "--applet $app: $src does not compile"
  n=0
  while IFS= read -r scpt; do   # the applet on the DMG and its copy inside RDNA4 Install.app
    mode=$(stat -f %Lp "$scpt"); cp "$OUT/applet.scpt" "$scpt"; chmod "$mode" "$scpt"; n=$((n + 1))
    app_of "$scpt" >> "$RESIGN"
  done < <(find "$DST" -type f -path "*/$app/Contents/Resources/Scripts/main.scpt")
  rm -f "$OUT/applet.scpt"
  [ "$n" -gt 0 ] || die "--applet $app: the base release has no such applet"
  echo "compiled applet $app from $src ($n places)"
done
# applets that changed, innermost first; RDNA4 Install.app itself is signed below, after its file list is rewritten
sort -u "$RESIGN" | awk '{ print length($0) "\t" $0 }' | sort -rn | cut -f2- | while IFS= read -r a; do
  [ "$a" = "$DST/RDNA4 Install.app" ] && continue
  /usr/bin/codesign --force --sign - "$a" >/dev/null 2>&1 || die "${a#"$DST"/} could not be signed"
  /usr/bin/codesign --verify --strict "$a" || die "${a#"$DST"/} does not verify"
  echo "signed again: ${a#"$DST"/}"
done
rm -f "$RESIGN"

if [ -n "$READFIRST" ]; then [ -f "$READFIRST" ] || die "--readfirst: $READFIRST not found"; cp "$READFIRST" "$DST/READ FIRST.txt"; fi
if [ -f "$DST/README.txt" ]; then
  sed -i '' -E "1s/^(RDNA4 driver )[0-9][^ ]* /\1$VER /" "$DST/README.txt"
  head -1 "$DST/README.txt" | /usr/bin/grep -qF "$VER" || die "README.txt line 1 does not name $VER"
fi

( cd "$I" && find . \( -type f -o -type l \) ! -name .DS_Store ! -name SHA256SUMS | sed 's|^\./||' | LC_ALL=C sort |
    while IFS= read -r f; do /usr/bin/shasum -a 256 "$f"; done > "$OUT/SHA256SUMS.new" && mv "$OUT/SHA256SUMS.new" SHA256SUMS )
echo "installer file list: $(wc -l < "$I/SHA256SUMS" | tr -d ' ') files"

/usr/bin/codesign --force --sign - "$DST/RDNA4 Install.app" >/dev/null 2>&1
/usr/bin/codesign --verify --strict "$DST/RDNA4 Install.app" || die "RDNA4 Install.app does not verify"
# the project's own bundles (Lilu and AMFIAnchor ship unsigned from upstream and are copied as they are)
for k in "$I"/payload/EFI-Kexts/Navi48*.kext "$I"/payload/EFI-Kexts/SMCNavi48GPU.kext "$I"/payload/Extensions/*.kext "$I"/payload/GPUBundles/*.bundle "$I"/payload/VideoPlugIns/*.bundle; do
  [ -d "$k" ] || continue
  /usr/bin/codesign --verify --strict "$k" || die "${k#"$I"/payload/} does not verify"
done

DMG="$OUT/rel/RDNA4-macOS-$VER.dmg"
/usr/bin/hdiutil create -quiet -volname "RDNA4 $VER" -srcfolder "$DST" -fs HFS+ -format UDZO "$DMG"
( cd "$OUT/rel" && /usr/bin/shasum -a 256 "RDNA4-macOS-$VER.dmg" | tee "SHA256SUMS-$VER.txt" )
