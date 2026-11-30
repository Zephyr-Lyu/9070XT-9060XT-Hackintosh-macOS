#!/bin/sh
# After a good one-boot trial: 10-bit stays on (rdna4-hdr=255 for every boot). Run as root. Off again: nvram rdna4-hdr=127 + restart.
set -eu
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
rm -f /Library/LaunchDaemons/com.navi48.hdr10trial.plist
/usr/sbin/nvram rdna4-hdr=255
echo "rdna4-hdr=$(/usr/sbin/nvram rdna4-hdr | cut -f2): 10-bit kalici"
