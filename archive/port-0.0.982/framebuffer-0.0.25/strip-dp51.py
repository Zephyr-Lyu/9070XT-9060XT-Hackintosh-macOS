#!/usr/bin/python3
# strip-dp51.py <rdna4fb tree> : turns the 0.0.24 RDNA4FB tree (framebuffer/rdna4fb) back into the 0.0.23 that the rc4k installer ships.
# 0.0.24 marks every change with "// DP51-BEGIN" ... "// DP51-END"; replaced code sits behind "#if 0" inside the markers. Removing every
# marked block (markers included) leaves the 0.0.23 code. Checked 23 Nov 2026: the rebuilt kext has the installed 0.0.23's strings and
# code except RDNA4FB::start (14 bytes, compiler codegen of the model-name choice). Info.plist is NOT touched: use the installed one.
import glob, os, sys
root = sys.argv[1]; n = 0
for p in glob.glob(os.path.join(root, 'src', '*')):
    try: s = open(p, encoding='utf-8').read()
    except (UnicodeDecodeError, IsADirectoryError): continue
    if 'DP51-BEGIN' not in s: continue
    out, skip = [], False
    for line in s.split('\n'):
        t = line.strip()
        if t.endswith('DP51-BEGIN'): skip = True; n += 1; continue
        if t.endswith('DP51-END'): skip = False; continue
        if not skip: out.append(line)
    open(p, 'w', encoding='utf-8').write('\n'.join(out))
print('DP51 blocks removed:', n)
