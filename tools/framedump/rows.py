#!/usr/bin/python3
# rows.py <file.bin> [first row [count]]: a buffer dump as rows of four floats (with the raw words when a value is not a plain number)
import struct, sys
b = open(sys.argv[1], 'rb').read(); lo = int(sys.argv[2]) if len(sys.argv) > 2 else 0; n = int(sys.argv[3]) if len(sys.argv) > 3 else 24
def f(u):
    v = struct.unpack('<f', struct.pack('<I', u))[0]
    if u == 0: return '0'
    if (u & 0x7f800000) == 0x7f800000: return 'x%08x' % u
    if abs(v) < 1e-6 or abs(v) > 1e7: return 'x%08x' % u
    return '%.5g' % v
for r in range(lo, min(lo + n, len(b) // 16)):
    w = struct.unpack('<4I', b[r * 16:r * 16 + 16]); print('%4d  %s' % (r, '  '.join('%-12s' % f(u) for u in w)))
