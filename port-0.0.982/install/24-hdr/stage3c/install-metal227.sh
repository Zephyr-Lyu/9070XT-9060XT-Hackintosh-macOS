#!/bin/sh
# Metal 227 (24 Nov 2026): HDR brightness pumping. In HDR mode a composite frame is presented only into a surface CoreDisplay's final pass has
# targeted since HDR came on (the working surface is never shown), and 'l10r' surfaces are display surfaces only with rdna4-hdr bit 128.
# Run as root, then restart at once.   Undo: rollback-metal227.sh
set -eu
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
B=$HOME/rdna4-build
/bin/sh "$B/r982d/install-metal.sh" 227 "$B/metal-build/in227/Navi48Metal.bundle" 226 "$B/backup/preMetal227"
rm -f /Library/LaunchDaemons/com.navi48.hdr10trial.plist
echo "Metal 227 KURULDU; rdna4-hdr=$(/usr/sbin/nvram rdna4-hdr | cut -f2) (degismedi). Simdi yeniden baslat."
