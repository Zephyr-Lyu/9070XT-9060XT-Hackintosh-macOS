#!/bin/sh
# Started by launchd (com.rdna4.adobe-mkl): patch new or updated Adobe MKL libraries. Uses the RDNA4 package's own Python.
D="/Library/Application Support/RDNA4/adobe-amd"
for P in /usr/local/navi48/python/bin/python3 /Library/Developer/CommandLineTools/usr/bin/python3; do
  [ -x "$P" ] && exec "$P" -I "$D/mklpatch.py" --apply
done
echo "$(date '+%Y-%m-%d %H:%M:%S') no python3 found (install the RDNA4 driver package first)"; exit 1
