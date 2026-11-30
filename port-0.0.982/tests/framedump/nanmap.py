#!/usr/bin/python3
# nanmap.py <out.png> <file.raw>...  like fd2png.py, but NaN / Inf pixels are drawn magenta (finding where a frame gets its NaNs)
import sys, struct, zlib, re, os
out, files = sys.argv[1], sys.argv[2:]
tiles = []
for f in files:
    m = re.search(r'-(\d+)x(\d+)\.raw$', f)
    if not m: continue
    w, h = int(m.group(1)), int(m.group(2)); b = open(f, 'rb').read()
    if len(b) < w * h * 8: continue
    v = struct.unpack('<%de' % (w * h * 4), b[:w * h * 8])
    ok = lambda x: x == x and abs(x) < 6.5e4
    lum = sorted(max(v[i], v[i + 1], v[i + 2]) for i in range(0, len(v), 4) if ok(v[i]) and ok(v[i + 1]) and ok(v[i + 2]))
    p = lum[int(len(lum) * 0.995)] if lum else 0.0
    k = 1.0 / p if p > 1.0 else (1.0 / p if 0 < p < 0.05 else 1.0)
    px = bytearray(w * h * 3); bad = 0
    for i in range(w * h):
        if not (ok(v[i * 4]) and ok(v[i * 4 + 1]) and ok(v[i * 4 + 2])): px[i * 3:i * 3 + 3] = b'\xff\x00\xff'; bad += 1; continue
        for c in range(3):
            x = v[i * 4 + c] * k; x = 0.0 if x < 0 else (1.0 if x > 1 else x)
            px[i * 3 + c] = int(255 * (x ** (1 / 2.2)) + 0.5)
    tiles.append((w, h, px)); print('%-46s bad pixels %d of %d' % (os.path.basename(f), bad, w * h))
if not tiles: sys.exit('no tiles')
cols = 3 if len(tiles) > 3 else len(tiles); tw = max(t[0] for t in tiles); th = max(t[1] for t in tiles); rows = (len(tiles) + cols - 1) // cols
W, H = cols * (tw + 4), rows * (th + 4); img = bytearray(b'\x30' * (W * H * 3))
for n, (w, h, px) in enumerate(tiles):
    ox, oy = (n % cols) * (tw + 4) + 2, (n // cols) * (th + 4) + 2
    for y in range(h): img[((oy + y) * W + ox) * 3:((oy + y) * W + ox + w) * 3] = px[y * w * 3:(y + 1) * w * 3]
raw = b''.join(b'\x00' + bytes(img[y * W * 3:(y + 1) * W * 3]) for y in range(H))
def ch(t, d): return struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d) & 0xffffffff)
open(out, 'wb').write(b'\x89PNG\r\n\x1a\n' + ch(b'IHDR', struct.pack('>IIBBBBB', W, H, 8, 2, 0, 0, 0)) + ch(b'IDAT', zlib.compress(raw, 6)) + ch(b'IEND', b''))
