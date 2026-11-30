#!/usr/bin/python3
# xhci-off.py <config.plist in> <config.plist out> <PCI device path>...
# Adds, for each PCI device path, an OpenCore DeviceProperties entry  class-code = FF FF FF FF, so that no macOS driver matches the
# device (here: the AM5 CPU's own xHCI controllers, which wake the board right after macOS reaches S5). Firmware, the OpenCore picker and
# other operating systems are not affected. The file is edited as TEXT (one insertion after DeviceProperties > Add's <dict>); the result
# must parse and must equal the old content plus exactly the new entries, otherwise nothing is written.
#   --remove : takes the entries out again (only entries that hold class-code alone).
import plistlib, sys, re

args = [a for a in sys.argv[1:] if a != '--remove']
remove = '--remove' in sys.argv[1:]
if len(args) < 3: sys.exit('usage: xhci-off.py [--remove] <in> <out> <PciRoot(...)/Pci(...)...>...')
src, dst, paths = args[0], args[1], args[2:]
for p in paths:
    if not re.fullmatch(r'PciRoot\(0x[0-9A-Fa-f]+\)(/Pci\(0x[0-9A-Fa-f]+,0x[0-9A-Fa-f]+\))+', p): sys.exit('bad device path: ' + p)
raw = open(src, 'rb').read()
text = raw.decode('utf-8')
old = plistlib.loads(raw)
add = old['DeviceProperties']['Add']
OFF = {'class-code': b'\xff\xff\xff\xff'}

def entry(p):
    return ('\t\t\t<key>%s</key>\n\t\t\t<dict>\n\t\t\t\t<key>class-code</key>\n\t\t\t\t<data>/////w==</data>\n\t\t\t</dict>\n' % p)

want = plistlib.loads(raw)
if remove:
    for p in paths:
        if p not in add: sys.exit('not present: ' + p)
        if add[p] != OFF: sys.exit('entry holds more than class-code, not touched: ' + p)
        e = entry(p)
        if text.count(e) != 1: sys.exit('entry text not found exactly once: ' + p)
        text = text.replace(e, '')
        del want['DeviceProperties']['Add'][p]
else:
    for p in paths:
        if p in add: sys.exit('already has an entry (not touched): ' + p)
    m = re.search(r'<key>DeviceProperties</key>\s*<dict>\s*<key>Add</key>\s*<dict>\n', text)
    if not m: sys.exit('DeviceProperties > Add <dict> not found in the expected form')
    text = text[:m.end()] + ''.join(entry(p) for p in paths) + text[m.end():]
    for p in paths: want['DeviceProperties']['Add'][p] = dict(OFF)
new = plistlib.loads(text.encode('utf-8'))
if new != want: sys.exit('result does not equal the old content plus the change; nothing written')
open(dst, 'wb').write(text.encode('utf-8'))
print('%s: %d entr%s %s' % (dst, len(paths), 'y' if len(paths) == 1 else 'ies', 'removed' if remove else 'added'))
