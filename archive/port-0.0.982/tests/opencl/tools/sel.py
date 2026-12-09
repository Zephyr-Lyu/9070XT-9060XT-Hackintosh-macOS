# Annotates otool disassembly of a function with the Objective-C selector / cstring each rip-relative load refers to.
# usage: python3 sel.py <binary> <symbol>
import subprocess, sys, re
B, S = sys.argv[1], sys.argv[2]
data = open(B, 'rb').read()
def cstr(a):
    e = data.index(b'\0', a); return data[a:e].decode('latin1')
sel = {}
for l in subprocess.run(['otool', '-v', '-s', '__DATA', '__objc_selrefs', B], capture_output=True, text=True).stdout.splitlines():
    m = re.match(r'([0-9a-f]{16})\s+0x([0-9a-f]+)', l)
    if m: sel[int(m.group(1), 16)] = cstr(int(m.group(2), 16) & 0xFFFFFFFFF)
cf = {}
o = subprocess.run(['otool', '-l', B], capture_output=True, text=True).stdout
m = re.search(r'sectname __cfstring\n\s+segname __DATA\w*\n\s+addr 0x([0-9a-f]+)\n\s+size 0x([0-9a-f]+)\n\s+offset (\d+)', o)
if m:
    addr, size, off = int(m.group(1), 16), int(m.group(2), 16), int(m.group(3))
    import struct
    for k in range(0, size, 32):
        ptr = struct.unpack_from('<Q', data, off + k + 16)[0] & 0xFFFFFFFFF
        try: cf[addr + k] = cstr(ptr)
        except Exception: pass
dis = subprocess.run(['otool', '-tV', '-p', S, B], capture_output=True, text=True).stdout.splitlines()[2:]
lines = []
for l in dis:
    m = re.match(r'([0-9a-f]{16})\s+(.*)', l)
    if m: lines.append((int(m.group(1), 16), m.group(2)))
for i, (a, ins) in enumerate(lines):
    if i + 1 < len(lines) and ins.startswith('ret') and False: pass
    note = ''
    m = re.search(r'(-?0x[0-9a-f]+)\(%rip\)', ins)
    if m and i + 1 < len(lines):
        t = lines[i + 1][0] + int(m.group(1), 16)
        if t in sel: note = '  ; @' + sel[t]
        elif t in cf: note = '  ; @"' + cf[t] + '"'
        elif 'leaq' in ins and t < len(data):
            try:
                s = cstr(t)
                if 3 < len(s) < 80 and s.isprintable(): note = '  ; "' + s + '"'
            except Exception: pass
    print('%x  %s%s' % (a, ins, note))
    if ins.startswith('retq') and i > 50 and len(sys.argv) < 4: pass
