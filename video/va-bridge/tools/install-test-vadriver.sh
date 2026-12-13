#!/bin/sh
# install-test-vadriver.sh: put a locally built Navi48VADriver.bundle into both places the release keeps it: the real folder
# /Library/GPUBundles/.Navi48VADriver.bundle.real and its second name under CoreTypes (Safari's GPU path). For testing a source change
# on the developer's own Mac. Build it with `make n48rel` (the installed kind: hardware decode on by default); the `n48` build decodes
# only while /private/tmp/n48va-record exists, so it is refused here.
#
#   sudo sh video/va-bridge/tools/install-test-vadriver.sh video/va-bridge/build/rel/Navi48VADriver.bundle
#
# Each place is swapped whole (a copy beside it, then renames), so a decoder already running keeps its mapped code; decoders started
# afterwards use the new one. No copy of the old bundle is kept: the way back is the release package's Update.
set -eu
NEW=${1:?usage: install-test-vadriver.sh <Navi48VADriver.bundle>}
[ "$(id -u)" = 0 ] || { echo "run with sudo" >&2; exit 1; }
B="$NEW/Contents/MacOS/Navi48VADriver"
[ -f "$B" ] && codesign --verify --strict "$NEW" || { echo "not a signed Navi48VADriver.bundle: $NEW" >&2; exit 1; }
strings "$B" | grep -q 'n48va-off' || { echo "not an installed-kind build (make n48rel): $NEW" >&2; exit 1; }
for T in /Library/GPUBundles/.Navi48VADriver.bundle.real /System/Library/CoreServices/CoreTypes.bundle/Contents/Library/RDNA4/Navi48VADriver.bundle; do
  [ -d "$T" ] || { echo "missing: $T" >&2; exit 1; }
  rm -rf "$T.new" "$T.old"
  ditto "$NEW" "$T.new"
  chown -R root:wheel "$T.new"
  mv "$T" "$T.old" && mv "$T.new" "$T" && rm -rf "$T.old"
  echo "installed: $T ($(md5 -q "$T/Contents/MacOS/Navi48VADriver"))"
done
echo "done: decoders started from now on use the new video driver"
