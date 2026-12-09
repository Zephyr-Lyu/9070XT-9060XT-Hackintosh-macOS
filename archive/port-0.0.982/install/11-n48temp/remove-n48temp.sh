#!/bin/sh
# remove-n48temp.sh: removes the local.n48temp LaunchDaemon, its program and its output file. Run as root.
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
/bin/launchctl bootout system/local.n48temp 2>/dev/null
/bin/rm -f /Library/LaunchDaemons/local.n48temp.plist /usr/local/libexec/n48temp /Users/Shared/n48-temp.txt /Users/Shared/n48-temp.txt.new /var/log/n48temp.err
echo "KALDIRILDI: local.n48temp"
