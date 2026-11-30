#!/usr/bin/python3
# spvloc.py <file.spv>...   prints every Input/Output variable of a SPIR-V module with its Location / BuiltIn decoration and name.
import sys, struct
for path in sys.argv[1:]:
    b = open(path, 'rb').read(); w = struct.unpack('<%dI' % (len(b) // 4), b[:len(b) // 4 * 4]); i = 5
    names, loc, builtin, var, flat = {}, {}, {}, {}, set()
    while i < len(w):
        op, n = w[i] & 0xffff, w[i] >> 16
        if n == 0: break
        if op == 5: names[w[i + 1]] = b[(i + 2) * 4:(i + n) * 4].split(b'\0')[0].decode('utf8', 'replace')
        elif op == 71:
            if w[i + 2] == 30: loc[w[i + 1]] = w[i + 3]
            elif w[i + 2] == 11: builtin[w[i + 1]] = w[i + 3]
            elif w[i + 2] == 14: flat.add(w[i + 1])
        elif op == 59 and w[i + 3] in (1, 3): var[w[i + 2]] = w[i + 3]
        i += n
    print(path.split('/')[-1][:16])
    for v, sc in sorted(var.items()):
        print('   %-6s id %-4d %-14s %s%s' % ('in' if sc == 1 else 'out', v, 'location %d' % loc[v] if v in loc else 'builtin %d' % builtin.get(v, -1), names.get(v, ''), ' flat' if v in flat else ''))
