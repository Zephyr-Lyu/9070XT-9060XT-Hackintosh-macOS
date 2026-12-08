#!/bin/bash
# same-code.sh A B : do two builds of the same driver binary carry the same machine code?
#
# Kernel extensions are built with -g, so two builds of identical source differ in their UUID and debug
# data and their SHA-256 never matches. This compares what runs: the disassembly of every __TEXT,__text
# instruction with the addresses taken out (and any __DATE__ / __TIME__ string the build embeds), plus the section's size.
#
#   tools/release/same-code.sh kernel/navi48-bringup/build/Navi48Bringup.kext \
#       "/Volumes/RDNA4 0.1.2/RDNA4 Install.app/Contents/Resources/Installer/payload/EFI-Kexts/Navi48Bringup.kext"
#
# Exit 0 and "SAME CODE" when they match, 1 and "CODE DIFFERS" when not.
set -euo pipefail
bin() {   # a .kext / .bundle folder or the Mach-O file itself
  if [ -d "$1" ]; then local n; n=$(/usr/bin/plutil -extract CFBundleExecutable raw "$1/Contents/Info.plist"); echo "$1/Contents/MacOS/$n"
  else echo "$1"; fi
}
[ $# -eq 2 ] || { echo "usage: $0 <build A> <build B>" >&2; exit 2; }
a=$(bin "$1"); b=$(bin "$2")
for f in "$a" "$b"; do [ -f "$f" ] || { echo "not found: $f" >&2; exit 2; }; done
code() { otool -tvV "$1" | sed 1d | awk '{ $1=""; print }' | sed -E 's/0x[0-9a-f]+//g; s/"([0-9]{2}:[0-9]{2}:[0-9]{2}|[A-Z][a-z]{2} +[0-9]{1,2} [0-9]{4})"/"<stamp>"/g' | /usr/bin/shasum -a 256 | cut -c1-64; }
size() { otool -l "$1" | awk '/sectname __text/{getline; getline; getline; print $2; exit}'; }
ca=$(code "$a"); cb=$(code "$b"); sa=$(size "$a"); sb=$(size "$b")
echo "A: text $sa, code $ca"
echo "B: text $sb, code $cb"
if [ "$ca" = "$cb" ] && [ "$sa" = "$sb" ]; then echo "SAME CODE"; else echo "CODE DIFFERS"; exit 1; fi
