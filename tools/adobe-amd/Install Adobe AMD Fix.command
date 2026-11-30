#!/bin/sh
# Adobe on an AMD Ryzen Hackintosh, automatic: every Adobe app's Intel MKL library is patched so it runs on an AMD CPU, again after
# every Adobe update or new Adobe app (a root service checks every 5 minutes and whenever /Applications changes). Needs Python 3: the
# RDNA4 driver package's, or the Command Line Tools'. Asks for your password once.
HERE="$(cd "$(dirname "$0")" && pwd)"
[ -x /usr/local/navi48/python/bin/python3 ] || [ -x /Library/Developer/CommandLineTools/usr/bin/python3 ] || { echo "Needs Python 3: install the RDNA4 driver package or run: xcode-select --install"; exit 1; }
ESC=$(printf '%s' "$HERE" | sed 's/\\/\\\\/g; s/"/\\"/g')
osascript -e "do shell script \"/bin/sh '$ESC/root-install.sh' '$ESC'\" with administrator privileges with prompt \"Adobe AMD Fix: install the automatic MKL patch service\"" || { echo "Cancelled."; exit 1; }
echo "Done. Log:"; tail -n 20 /var/log/rdna4-adobe-mkl.log 2>/dev/null
