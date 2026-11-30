#!/bin/sh
# install-n48temp.sh: installs n48temp as a root LaunchDaemon (local.n48temp) that writes the GPU temperature and fan speed to
# /Users/Shared/n48-temp.txt every 3 s (registers only, no firmware message). Undo: remove-n48temp.sh. Run as root.
set -eu
D=$HOME/rdna4-build/lol-test/thm
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
/bin/mkdir -p /usr/local/libexec
/usr/bin/install -m 755 -o root -g wheel "$D/n48temp" /usr/local/libexec/n48temp
/usr/bin/install -m 644 -o root -g wheel "$D/local.n48temp.plist" /Library/LaunchDaemons/local.n48temp.plist
/bin/launchctl bootout system/local.n48temp 2>/dev/null || true
/bin/launchctl bootstrap system /Library/LaunchDaemons/local.n48temp.plist
/bin/launchctl enable system/local.n48temp
echo "KURULDU: local.n48temp -> /Users/Shared/n48-temp.txt"
