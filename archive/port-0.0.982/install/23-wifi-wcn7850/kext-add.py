#!/usr/bin/python3
# kext-add.py <config in> <config out> : appends ONE Kernel > Add entry for AirportWCN7850.kext (MinKernel 25.0.0) as TEXT, just before
# the closing </array> of Kernel > Add. The result must parse and equal the old content plus exactly that entry, else nothing is written.
import plistlib, re, sys
src, dst = sys.argv[1], sys.argv[2]
raw = open(src, 'rb').read(); text = raw.decode('utf-8'); old = plistlib.loads(raw)
ENTRY = {'Arch': 'Any', 'BundlePath': 'AirportWCN7850.kext', 'Comment': 'AirportWCN7850.kext', 'Enabled': True,
         'ExecutablePath': 'Contents/MacOS/AirportWCN7850', 'MaxKernel': '', 'MinKernel': '25.0.0', 'PlistPath': 'Contents/Info.plist'}
if any(e.get('BundlePath') == ENTRY['BundlePath'] for e in old['Kernel']['Add']): sys.exit('already present')
m = re.search(r'<key>Kernel</key>\s*<dict>\s*<key>Add</key>\s*<array>', text)
if not m: sys.exit('Kernel > Add <array> not found in the expected form')
# the matching </array>: count nested <array> / </array> from the opening tag
depth, i = 1, m.end()
for t in re.finditer(r'<array>|</array>|<array/>', text[i:]):
    if t.group() == '<array>': depth += 1
    elif t.group() == '</array>':
        depth -= 1
        if depth == 0: close = i + t.start(); break
else: sys.exit('closing </array> not found')
ind = '\t\t\t'
def kv(k, v):
    if isinstance(v, bool): return f'{ind}\t<key>{k}</key>\n{ind}\t<{"true" if v else "false"}/>\n'
    return f'{ind}\t<key>{k}</key>\n{ind}\t<string>{v}</string>\n'
block = f'{ind}<dict>\n' + ''.join(kv(k, ENTRY[k]) for k in sorted(ENTRY)) + f'{ind}</dict>\n'
line_start = text.rfind('\n', 0, close) + 1
new_text = text[:line_start] + block + text[line_start:]
want = plistlib.loads(raw); want['Kernel']['Add'].append(dict(ENTRY))
if plistlib.loads(new_text.encode('utf-8')) != want: sys.exit('result does not equal the old content plus the entry; nothing written')
open(dst, 'wb').write(new_text.encode('utf-8'))
print(f'{dst}: AirportWCN7850 entry appended as Kernel > Add [{len(old["Kernel"]["Add"])}]')
