#!/bin/sh
# gpubundle-links.sh - Safari's view of the GPU bundles (Navi48Metal and Navi48VADriver).
#
# Why: Safari's GPU process (com.apple.WebKit.GPU) may map code only from a few system places (its sandbox profile
# com.apple.WebKit.GPUProcess.sb: /System/Library/CoreServices, /System/Library/Extensions, /System/Library/Frameworks, ...), never
# from /Library/GPUBundles, while Metal and the video decode framework look their plug-ins up only at /Library/GPUBundles/<name>.bundle.
# So that path is a link to the same bundle under a second name in such a place; the real folder stays beside it as
# /Library/GPUBundles/.<name>.bundle.real. The second name is made of HARD LINKS (the same files, no copy, no extra disk space; both
# names are on the Data volume); only where hard links cannot be made (another volume) it is a copy.
#
# Where (rc7l): /System/Library/CoreServices/CoreTypes.bundle/Contents/Library/RDNA4. macOS makes CoreTypes.bundle/Contents/Library a
# firmlink into the Data volume (/usr/share/firmlinks), so it is written with the SIP setting the installer needs anyway
# (csr-active-config 03000000) while the system volume stays sealed: authenticated root may stay ON, no snapshot, no Recovery step.
#
# Who: the installer makes it at install / update (it runs this script); the boot guard (nbguard.sh) runs it at every start,
# before it waits for anything, and only repairs: silent while all is in order, one log line per change.
#   real folder, no link                         -> second name made, checked, linked
#   link to it, same code as the real folder     -> nothing (the usual start)
#   link to it, other code or gone               -> made again (a driver replaced by hand, a macOS update that cleaned the folder)
#   link to an older system-volume copy          -> moved to the second name (installs before rc7l)
#   cannot be made                               -> nothing changed, Safari draws / decodes in software, logged once
# "Same code" = the bundle version + the CDHash of its signature (the signature seals every file of the bundle, e.g.
# libvulkan_radeon.dylib); a new second name must also pass codesign --verify --strict --deep before it is linked. Unsigned bundles (the
# installer's fake-mode tests) fall back to sha256 of the executable and of _CodeSignature/CodeResources.
#
# Off: /usr/local/navi48/nb/no-safari-gpu (RDNA4 Settings / RDNA4 Control write it): the links are taken back, the second name removed.
# Then only the pre-rc7l way remains: copies on the system volume made by an older installer (nb/metal-system-link,
# nb/vadriver-system-link), linked while their code equals the real folder.
GPUB=${N48G_GPUB:-/Library/GPUBundles}
SYSEXT=${N48G_SYSEXT:-/System/Library/Extensions}
DATA=${N48G_DATA:-/System/Library/CoreServices/CoreTypes.bundle/Contents/Library/RDNA4}
NB=${N48G_DIR:-/usr/local/navi48/nb}
LOG=${N48G_LOG:-/var/log/navi48-nbguard.log}
WHO=${N48G_WHO:-guard}
CS=${N48G_CODESIGN:-/usr/bin/codesign}
PB=/usr/libexec/PlistBuddy

now() { /bin/date '+%Y-%m-%d %H:%M:%S'; }
say() {   # $1 state, $2 text: logged only when the state is not the one logged last (for this bundle)
  [ "$(/bin/cat "$LAST" 2>/dev/null)" = "$1" ] && return 0
  echo "$1" > "$LAST" 2>/dev/null
  echo "$(now) $WHO: $LABEL link: $2" >> "$LOG"
}
act() { echo "$1" > "$LAST" 2>/dev/null; echo "$(now) $WHO: $LABEL link: $2" >> "$LOG"; }   # a change made now: always logged
sha() { [ -f "$1" ] && /usr/bin/openssl dgst -sha256 "$1" 2>/dev/null | /usr/bin/awk '{print $NF}'; }
cdhash() { "$CS" -d --verbose=3 "$1" 2>&1 | /usr/bin/sed -n 's/^CDHash=//p' | /usr/bin/head -1; }
ident() {   # the code identity of a bundle folder, or nothing
  v=$($PB -c 'Print :CFBundleVersion' "$1/Contents/Info.plist" 2>/dev/null) || return 0
  [ -n "$v" ] || return 0
  h=$(cdhash "$1")
  if [ -n "$h" ]; then echo "$v cd:$h"; return 0; fi
  x=$($PB -c 'Print :CFBundleExecutable' "$1/Contents/Info.plist" 2>/dev/null) || return 0
  e=$(sha "$1/Contents/MacOS/$x"); c=$(sha "$1/Contents/_CodeSignature/CodeResources")
  [ -n "$e" ] && [ -n "$c" ] && echo "$v $e $c"
  return 0
}
ver() { echo "$1" | /usr/bin/cut -d' ' -f1; }
short() { echo "$1" | /usr/bin/awk '{print $1 ", " substr($2, 1, 15)}'; }
on() { [ ! -f "$NB/no-safari-gpu" ]; }

copy_make() {   # $1 source bundle, $2 its identity: $C made anew (hard links, else a copy) beside the old one, checked, then swapped in
  /bin/mkdir -p "$DATA" 2>/dev/null && /bin/chmod 755 "$DATA" 2>/dev/null || return 1
  /bin/rm -rf "$C.new" 2>/dev/null
  if [ "$(/usr/bin/stat -f %d "$1" 2>/dev/null)" = "$(/usr/bin/stat -f %d "$DATA" 2>/dev/null)" ] && /bin/mkdir "$C.new" 2>/dev/null &&
     ( cd "$1" && /bin/pax -rwl . "$C.new" ) 2>/dev/null; then :
  else /bin/rm -rf "$C.new"; /usr/bin/ditto "$1" "$C.new" 2>/dev/null || { /bin/rm -rf "$C.new"; return 1; }; fi
  /usr/sbin/chown -R 0:0 "$C.new" 2>/dev/null; /bin/chmod -R go-w "$C.new" 2>/dev/null
  if [ "$(ident "$C.new")" != "$2" ]; then /bin/rm -rf "$C.new"; return 1; fi
  case "$2" in *" cd:"*) "$CS" --verify --strict --deep "$C.new" >/dev/null 2>&1 || { /bin/rm -rf "$C.new"; return 1; } ;; esac
  /bin/rm -rf "$C" && /bin/mv "$C.new" "$C"
}
relink() {   # $G pointed at $1 in one rename (a reader never finds the path missing), then checked against $2
  /bin/rm -f "$G.new"; /bin/ln -s "$1" "$G.new" && /bin/mv -fh "$G.new" "$G" && [ "$(ident "$G")" = "$2" ]
}
unlink_real() {   # $1 state, $2 text: the real folder back at $G
  if /bin/rm -f "$G" && /bin/mv "$REAL" "$G"; then act "$1" "$2: the real folder is back at $G ($SOFT)"
  else say "$1-failed" "$2, but the real folder could not be put back"; fi
}
copy_drop() { [ -e "$C" ] || [ -e "$C.new" ] || return 0; /bin/rm -rf "$C" "$C.new"; /bin/rmdir "$DATA" 2>/dev/null; return 0; }

one() {   # $1 bundle name, $2 log label, $3 old system-copy flag, $4 state file, $5 what Safari does without the link
  G="$GPUB/$1.bundle"; REAL="$GPUB/.$1.bundle.real"; S="$SYSEXT/$1.bundle"; C="$DATA/$1.bundle"
  LABEL=$2; FLAG="$NB/$3"; LAST="$NB/$4"; SOFT=$5
  if [ ! -e "$G" ] && [ ! -L "$G" ]; then   # a start that stopped between the two steps of a link
    if [ -d "$REAL" ] && [ ! -L "$REAL" ]; then /bin/mv "$REAL" "$G" && act recovered "$G was missing: the real folder put back"; fi
    [ -e "$G" ] || return 0
  fi
  if [ -L "$G" ]; then
    if [ ! -d "$REAL" ] || [ -L "$REAL" ]; then say noreal "$G is a link but $REAL is missing: left as it is"; return 0; fi
    t=$(/usr/bin/readlink "$G"); ir=$(ident "$REAL")
    if [ -z "$ir" ]; then say noident "$REAL has no readable code identity: link left as it is"; return 0; fi
    if ! on; then
      if [ "$t" = "$C" ]; then unlink_real off "Safari GPU path switched off"; copy_drop; one "$@"; return 0; fi
      copy_drop
    elif [ "$t" = "$C" ] || [ "$t" = "$S" ]; then
      if [ "$t" = "$C" ] && [ "$(ident "$C")" = "$ir" ]; then say linked "$G -> $C ($(ver "$ir"))"; return 0; fi
      if ! copy_make "$REAL" "$ir"; then
        if [ "$t" = "$C" ]; then unlink_real copy-failed "$C could not be made again"
        else say copy-failed "$C could not be made: the link to $t stays"; fi
        return 0
      fi
      if relink "$C" "$ir"; then act linked "$G -> $C ($(ver "$ir")), made again"
      else unlink_real link-failed "the link to $C could not be made"; fi
      return 0
    fi
    # switched off: an older system copy (or a link made by hand) is only checked
    if [ ! -d "$t" ]; then unlink_real gone "the system copy $t is gone (macOS update?)"; return 0; fi
    it=$(ident "$t")
    if [ "$it" != "$ir" ]; then unlink_real differs "the system copy has other code ($(short "$it")) than the installed bundle ($(short "$ir"))"; return 0; fi
    say linked-system "$G -> $t ($(ver "$ir"))"
    return 0
  fi
  [ -d "$G" ] || return 0
  if [ -e "$REAL" ] || [ -L "$REAL" ]; then say stale-real "$REAL exists beside the real folder: not linked"; return 0; fi
  ig=$(ident "$G")
  if [ -z "$ig" ]; then say noident "$G has no readable code identity: not linked"; return 0; fi
  if on; then
    if ! copy_make "$G" "$ig"; then say copy-failed "$C could not be made (System Integrity Protection?): not linked, $SOFT"; return 0; fi
    target=$C
  else
    copy_drop
    [ -f "$FLAG" ] || { say off "Safari GPU path switched off: not linked, $SOFT"; return 0; }
    if [ ! -d "$S" ]; then say wait-copy "Safari GPU path switched off and no system copy at $S: not linked, $SOFT"; return 0; fi
    if [ "$(ident "$S")" != "$ig" ]; then say wait-differs "Safari GPU path switched off and the system copy has other code: not linked, $SOFT"; return 0; fi
    target=$S
  fi
  if /bin/mv "$G" "$REAL"; then
    if /bin/ln -s "$target" "$G" && [ "$(ident "$G")" = "$ig" ]; then act linked "$G -> $target ($(ver "$ig"))"
    else /bin/rm -f "$G"; /bin/mv "$REAL" "$G"; act link-failed "the link could not be made: real folder kept"; fi
  fi
  return 0
}

one Navi48Metal Metal metal-system-link metal-link.last "Safari draws in software"
one Navi48VADriver "Video driver" vadriver-system-link vadriver-link.last "Safari decodes H.264 / HEVC in software"
exit 0
