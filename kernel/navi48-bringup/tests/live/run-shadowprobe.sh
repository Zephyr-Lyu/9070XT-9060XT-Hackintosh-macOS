#!/bin/bash
# Live test of the shadow token on the card (kernel 0.1.164 or later, the driver installed and running). Not part of `make test`.
#   tests/live/run-shadowprobe.sh <folder with include/vulkan>      e.g. a checkout of KhronosGroup/Vulkan-Headers
# Builds shadowprobe.c under the name of an application the kernel admits, starts an owner process and an attacker process.
set -u
VK=${1:?usage: $0 <Vulkan headers folder (the one that holds include/vulkan)>}
D="$(cd "$(dirname "$0")" && pwd)"
LIB=${N48_RADV_LIB:-/Library/GPUBundles/Navi48Metal.bundle/Contents/Resources/libvulkan_radeon.dylib}
W=$(mktemp -d "${TMPDIR:-/tmp}/n48-shadowprobe.XXXXXX") || exit 2
trap 'rm -rf "${W:?}"' EXIT
NAME=${N48_PROBE_NAME:-Chess}             # a name of the default allow-list (services/navi48/apps); N48_PROBE_NAME picks another
cc -O1 -Wall -Wextra -I"$VK/include" -o "$W/$NAME" "$D/shadowprobe.c" -framework IOSurface -framework CoreFoundation || exit 2
mkfifo "$W/hold"
"$W/$NAME" "$LIB" owner "$W/info" < "$W/hold" & OWNER=$!
exec 9> "$W/hold"                                  # keeps the owner waiting until this script lets go
for _ in $(seq 1 100); do [ -s "$W/info" ] && break; kill -0 "$OWNER" 2>/dev/null || break; /bin/sleep 0.1; done
if [ ! -s "$W/info" ]; then echo "the owner did not come up"; exec 9>&-; wait "$OWNER"; exit 1; fi
"$W/$NAME" "$LIB" attacker "$W/info"; RC=$?
exec 9>&-; wait "$OWNER"
exit $RC
