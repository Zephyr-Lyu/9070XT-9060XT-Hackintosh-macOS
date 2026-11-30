#!/bin/sh
# Root half of "Install Adobe AMD Fix.command" (run through macOS's administrator dialog). $1 = this folder.
set -e
SRC="$1"; D="/Library/Application Support/RDNA4/adobe-amd"
mkdir -p "$D"
for f in mklpatch.py run.sh; do cp "$SRC/$f" "$D/$f"; done
xattr -c "$D/mklpatch.py" "$D/run.sh" 2>/dev/null || true
rm -f "$D/AdobeWatch"          # AdobeWatch lives in the user's Library now
chown -R root:wheel "$D"; chmod 755 "$D" "$D/run.sh"; chmod 644 "$D/mklpatch.py"
cp "$SRC/com.rdna4.adobe-mkl.plist" /Library/LaunchDaemons/; chown root:wheel /Library/LaunchDaemons/com.rdna4.adobe-mkl.plist; chmod 644 /Library/LaunchDaemons/com.rdna4.adobe-mkl.plist
launchctl bootout system/com.rdna4.adobe-mkl 2>/dev/null || true
launchctl bootstrap system /Library/LaunchDaemons/com.rdna4.adobe-mkl.plist
/bin/sh "$D/run.sh" >> /var/log/rdna4-adobe-mkl.log 2>&1 || true
