#!/usr/bin/python3
# fd2png.py <out.png> <file.raw>...   contact sheet of frame-dump files (Navi48Metal frame dump: RGBA half floats, the size is in the name
# p<seq>-a<att>-<w>x<h>-pf<fmt>-<dw>x<dh>.raw). Every tile is scaled by its own exposure (1 / the 99.5th percentile of max(r, g, b), at
# most 1 for plain 0..1 pictures) and gamma-encoded; the tile's sequence number is NOT drawn (see the printed list for the order).
import sys, struct, zlib, re, os
out, files = sys.argv[1], sys.argv[2:]
tiles = []
for f in files:
    m = re.search(r'-(\d+)x(\d+)\.raw$', f)
    if not m: continue
    w, h = int(m.group(1)), int(m.group(2)); b = open(f, 'rb').read()
    if len(b) < w * h * 8: continue
    v = struct.unpack('<%de' % (w * h * 4), b[:w * h * 8])
    lum = sorted(max(v[i], v[i + 1], v[i + 2]) for i in range(0, len(v), 4) if v[i] == v[i])
    p = lum[int(len(lum) * 0.995)] if lum else 0.0
    k = 1.0 / p if p > 1.0 else (1.0 / p if 0 < p < 0.05 else 1.0)
    px = bytearray(w * h * 3)
    for i in range(w * h):
        for c in range(3):
            x = v[i * 4 + c] * k
            x = 0.0 if not (x == x) or x < 0 else (1.0 if x > 1 else x)
            px[i * 3 + c] = int(255 * (x ** (1 / 2.2)) + 0.5)
    tiles.append((os.path.basename(f), w, h, px, p, k))
    print('%-46s 99.5%% level %.4g, shown x%.3g' % (os.path.basename(f), p, k))
if not tiles: sys.exit('no tiles')
cols = 4 if len(tiles) > 4 else len(tiles); tw = max(t[1] for t in tiles); th = max(t[2] for t in tiles); rows = (len(tiles) + cols - 1) // cols
W, H = cols * (tw + 4), rows * (th + 4); img = bytearray(b'\x30' * (W * H * 3))
for n, (name, w, h, px, p, k) in enumerate(tiles):
    ox, oy = (n % cols) * (tw + 4) + 2, (n // cols) * (th + 4) + 2
    for y in range(h): img[((oy + y) * W + ox) * 3:((oy + y) * W + ox + w) * 3] = px[y * w * 3:(y + 1) * w * 3]
raw = b''.join(b'\x00' + bytes(img[y * W * 3:(y + 1) * W * 3]) for y in range(H))
def chunk(t, d): return struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d) & 0xffffffff)
open(out, 'wb').write(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', W, H, 8, 2, 0, 0, 0)) + chunk(b'IDAT', zlib.compress(raw, 6)) + chunk(b'IEND', b''))
print('wrote', out, '%dx%d' % (W, H))
