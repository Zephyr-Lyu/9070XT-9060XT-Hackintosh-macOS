#!/bin/sh
# gpubundle-links.sh - Safari's links to the system copies of the GPU bundles (Navi48Metal and Navi48VADriver). Run by the boot guard
# (nbguard.sh) at every start, before it waits for anything; cheap (one plist read + two sha256 per copy) and silent while everything
# is in order.
#
# The installer's optional "system video" step (n48-install-root.sh system-video, only with authenticated root off) puts identical
# copies of Navi48Metal.bundle and Navi48VADriver.bundle into /System/Library/Extensions and leaves one flag per bundle
# (nb/metal-system-link, nb/vadriver-system-link). Safari's GPU process (com.apple.WebKit.GPU) may map code from there but not from
# /Library/GPUBundles, while Metal and the video decode framework find their plug-ins only at /Library/GPUBundles/<name>.bundle.
# So that path becomes a link to the system copy; the real folder stays beside it as /Library/GPUBundles/.<name>.bundle.real.
# Every bundle is handled on its own, with the same rules:
#
#   flag + real folder + system copy with the same code           -> link made (the new snapshot runs only after a restart: never earlier)
#   link + its target gone (a macOS update replaced the system)   -> link replaced by the real folder
#   link + target code differs from the real folder (driver updated, system copy not)  -> link replaced by the real folder
# Without the Metal link Safari draws in software; without the video driver link Safari decodes H.264 / HEVC in software
# (AppleH264SW); everything else is unchanged. "Same code" = CFBundleVersion + sha256 of the main executable + sha256 of
# _CodeSignature/CodeResources (the seal covers every resource, e.g. libvulkan_radeon.dylib).
# A link without the flag (made by hand) is only checked, never made. Every change made is logged; a state that needs no change is
# logged once, until it changes (nb/metal-link.last, nb/vadriver-link.last).
GPUB=${N48G_GPUB:-/Library/GPUBundles}
SYSEXT=${N48G_SYSEXT:-/System/Library/Extensions}
NB=${N48G_DIR:-/usr/local/navi48/nb}
LOG=${N48G_LOG:-/var/log/navi48-nbguard.log}
PB=/usr/libexec/PlistBuddy

now() { /bin/date '+%Y-%m-%d %H:%M:%S'; }
say() {   # $1 state, $2 text: logged only when the state is not the one logged last (for this bundle)
  [ "$(/bin/cat "$LAST" 2>/dev/null)" = "$1" ] && return 0
  echo "$1" > "$LAST" 2>/dev/null
  echo "$(now) guard: $LABEL link: $2" >> "$LOG"
}
act() { echo "$1" > "$LAST" 2>/dev/null; echo "$(now) guard: $LABEL link: $2" >> "$LOG"; }   # a change made now: always logged
sha() { [ -f "$1" ] && /usr/bin/openssl dgst -sha256 "$1" 2>/dev/null | /usr/bin/awk '{print $NF}'; }
ident() {   # the code identity of a bundle folder, or nothing
  v=$($PB -c 'Print :CFBundleVersion' "$1/Contents/Info.plist" 2>/dev/null) || return 0
  x=$($PB -c 'Print :CFBundleExecutable' "$1/Contents/Info.plist" 2>/dev/null) || return 0
  e=$(sha "$1/Contents/MacOS/$x"); c=$(sha "$1/Contents/_CodeSignature/CodeResources")
  [ -n "$v" ] && [ -n "$e" ] && [ -n "$c" ] && echo "$v $e $c"
  return 0
}
short() { echo "$1" | /usr/bin/awk '{print $1 ", " substr($2, 1, 12)}'; }   # version + start of the executable's sha256
unlink_real() {   # $1 why (state), $2 text
  if /bin/rm -f "$G" && /bin/mv "$REAL" "$G"; then act "$1" "$2: link replaced by the real folder ($SOFT until the system copy matches again)"
  else say "$1-failed" "$2, but the real folder could not be put back"; fi
}

one() {   # $1 bundle name, $2 log label, $3 flag file name, $4 state file name, $5 what Safari does without the link
  G="$GPUB/$1.bundle"; REAL="$GPUB/.$1.bundle.real"; S="$SYSEXT/$1.bundle"
  LABEL=$2; FLAG="$NB/$3"; LAST="$NB/$4"; SOFT=$5
  if [ -L "$G" ]; then
    if [ ! -d "$REAL" ] || [ -L "$REAL" ]; then say noreal "$G is a link but $REAL is missing: left as it is"; return 0; fi
    t=$(/usr/bin/readlink "$G")
    if [ ! -d "$t" ]; then unlink_real gone "the system copy $t is gone (macOS update?)"; return 0; fi
    it=$(ident "$t"); ir=$(ident "$REAL")
    if [ -z "$ir" ]; then say noident "$REAL has no readable code identity: link left as it is"; return 0; fi
    if [ "$it" != "$ir" ]; then unlink_real differs "the system copy has other code ($(short "$it")) than the installed bundle ($(short "$ir"))"; return 0; fi
    say linked "$G -> $t ($(echo "$ir" | /usr/bin/cut -d' ' -f1))"
    return 0
  fi
  if [ ! -e "$G" ]; then            # a start that stopped between the two steps of the link
    if [ -d "$REAL" ] && [ ! -L "$REAL" ]; then /bin/mv "$REAL" "$G" && act recovered "$G was missing: the real folder put back"; fi
    return 0
  fi
  [ -f "$FLAG" ] || return 0        # the system-video step was not done for this bundle: nothing to make
  [ -d "$G" ] || return 0
  if [ -e "$REAL" ]; then say stale-real "$REAL exists beside the real folder: not linked"; return 0; fi
  if [ ! -d "$S" ]; then say wait-copy "no system copy at $S (restart pending, or a macOS update replaced the system volume: run the installer's system-video step again)"; return 0; fi
  ig=$(ident "$G"); is=$(ident "$S")
  if [ -z "$ig" ] || [ "$ig" != "$is" ]; then say wait-differs "the system copy has other code than the installed bundle: not linked (run the installer's system-video step again)"; return 0; fi
  if /bin/mv "$G" "$REAL"; then
    if /bin/ln -s "$S" "$G" && [ "$(ident "$G")" = "$ig" ]; then act linked "made $G -> $S ($(echo "$ig" | /usr/bin/cut -d' ' -f1))"
    else /bin/rm -f "$G"; /bin/mv "$REAL" "$G"; act link-failed "the link could not be made: real folder kept"; fi
  fi
  return 0
}

one Navi48Metal Metal metal-system-link metal-link.last "Safari draws in software"
one Navi48VADriver "Video driver" vadriver-system-link vadriver-link.last "Safari decodes H.264 / HEVC in software"
exit 0
