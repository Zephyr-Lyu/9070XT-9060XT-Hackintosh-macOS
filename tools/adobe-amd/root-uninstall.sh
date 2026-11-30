#!/bin/sh
# Root half of "Uninstall Adobe AMD Fix.command": stop the service, put the original MKL libraries back, remove the files.
D="/Library/Application Support/RDNA4/adobe-amd"
launchctl bootout system/com.rdna4.adobe-mkl 2>/dev/null
rm -f /Library/LaunchDaemons/com.rdna4.adobe-mkl.plist
for P in /usr/local/navi48/python/bin/python3 /Library/Developer/CommandLineTools/usr/bin/python3; do
  [ -x "$P" ] && { "$P" -I "$D/mklpatch.py" --restore >> /var/log/rdna4-adobe-mkl.log 2>&1; break; }
done
rm -rf "$D"
