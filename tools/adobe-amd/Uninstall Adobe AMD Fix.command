#!/bin/sh
# Removes the automatic MKL patch service (the original Adobe libraries it replaced are put back) and AdobeWatch; Adobe's own
# login services start at login again.
HERE="$(cd "$(dirname "$0")" && pwd)"
U=$(id -u)
launchctl bootout gui/$U/local.rdna4.adobewatch 2>/dev/null; rm -f ~/Library/LaunchAgents/local.rdna4.adobewatch.plist "$HOME/Library/Application Support/RDNA4/AdobeWatch"
for l in com.adobe.AdobeCreativeCloud com.adobe.ccxprocess com.adobe.GC.AGM com.adobe.GC.Scheduler-1.0; do launchctl enable gui/$U/$l; done
for e in com.adobe.acc.anc.AdobeCreativeCloud.AdobeContextMenuExtension com.adobe.accmac.ACCFinderSync; do pluginkit -e use -i $e 2>/dev/null; done
ESC=$(printf '%s' "$HERE" | sed 's/\\/\\\\/g; s/"/\\"/g')
osascript -e "do shell script \"/bin/sh '$ESC/root-uninstall.sh'\" with administrator privileges with prompt \"Adobe AMD Fix: uninstall\"" && echo "Removed. Takes full effect at the next login."
