#!/bin/sh
# Optional: AdobeWatch keeps Adobe's background services (Creative Cloud login agents, Finder extensions) off while no Adobe app is open,
# and stops them 10 s after the last Adobe app closes. Creative Cloud then opens only when you click it. No password needed.
HERE="$(cd "$(dirname "$0")" && pwd)"
U=$(id -u)
launchctl bootout gui/$U/local.rdna4.adobewatch 2>/dev/null
W="$HOME/Library/Application Support/RDNA4"; mkdir -p "$W" ~/Library/LaunchAgents
cp "$HERE/bin/AdobeWatch" "$W/AdobeWatch" && chmod 755 "$W/AdobeWatch" && xattr -c "$W/AdobeWatch" 2>/dev/null
sed "s#__HOME__#$HOME#" "$HERE/local.rdna4.adobewatch.plist" > ~/Library/LaunchAgents/local.rdna4.adobewatch.plist
launchctl bootstrap gui/$U ~/Library/LaunchAgents/local.rdna4.adobewatch.plist && echo "AdobeWatch on. Log: ~/Library/Logs/AdobeWatch.log"
