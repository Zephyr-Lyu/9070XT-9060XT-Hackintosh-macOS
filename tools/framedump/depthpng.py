#!/usr/bin/python3
# depthpng.py <out.png> <file.d16|.d32> [x0 y0 x1 y1 [step]]: a depth dump of the probe as a grey picture (near = dark ... far = light,
# stretched between the smallest and the largest value below 1; exactly 1.0 = cleared = blue), optionally a rectangle, every <step>-th texel.
import sys, struct, zlib, re
out, f = sys.argv[1], sys.argv[2]; m = re.search(r'-(\d+)x(\d+)\.d(16|32)$', f); w, h, bits = int(m.group(1)), int(m.group(2)), int(m.group(3))
x0, y0, x1, y1 = (int(a) for a in sys.argv[3:7]) if len(sys.argv) >= 7 else (0, 0, w, h); st = int(sys.argv[7]) if len(sys.argv) > 7 else max(1, (x1 - x0) // 1024)
b = open(f, 'rb').read(); import array
a = array.array('H' if bits == 16 else 'f'); a.frombytes(b[:w * h * (2 if bits == 16 else 4)])
top = 65535 if bits == 16 else 1.0
W, H = (x1 - x0) // st, (y1 - y0) // st; vals = [a[(y0 + y * st) * w + x0 + x * st] for y in range(H) for x in range(W)]
live = [v for v in vals if v < top]; lo, hi = (min(live), max(live)) if live else (0, 1)
print('%dx%d from %d,%d step %d: cleared texels %d of %d, depth range %.5f .. %.5f' % (W, H, x0, y0, st, len(vals) - len(live), len(vals), lo / top, hi / top))
img = bytearray()
for y in range(H):
    img += b'\x00'
    for x in range(W):
        v = vals[y * W + x]
        if v >= top: img += b'\x20\x30\x80'
        else: g = int(255 * (v - lo) / (hi - lo)) if hi > lo else 128; img += bytes((g, g, g))
def ch(t, d): return struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d) & 0xffffffff)
open(out, 'wb').write(b'\x89PNG\r\n\x1a\n' + ch(b'IHDR', struct.pack('>IIBBBBB', W, H, 8, 2, 0, 0, 0)) + ch(b'IDAT', zlib.compress(bytes(img), 6)) + ch(b'IEND', b''))
