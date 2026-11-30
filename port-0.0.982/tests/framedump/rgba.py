#!/usr/bin/python3
# rgba.py <out.png> <file.raw>...: every frame-dump file as two tiles: its colour (clamped 0..1, gamma) and its alpha (grey; alpha 0 = red)
import sys, struct, zlib, re, os
out, files = sys.argv[1], sys.argv[2:]; tiles = []
for f in files:
    m = re.search(r'-(\d+)x(\d+)\.raw$', f)
    if not m: continue
    w, h = int(m.group(1)), int(m.group(2)); b = open(f, 'rb').read()
    if len(b) < w * h * 8: continue
    v = struct.unpack('<%de' % (w * h * 4), b[:w * h * 8]); c = bytearray(w * h * 3); a = bytearray(w * h * 3); zero = 0
    for i in range(w * h):
        for k in range(3):
            x = v[i * 4 + k]; x = 0.0 if not (x == x) or x < 0 else (1.0 if x > 1 else x); c[i * 3 + k] = int(255 * (x ** (1 / 2.2)) + 0.5)
        al = v[i * 4 + 3]
        if al <= 0: a[i * 3:i * 3 + 3] = b'\xff\x00\x00'; zero += 1
        else: g = int(255 * min(1.0, al)); a[i * 3:i * 3 + 3] = bytes((g, g, g))
    tiles.append((w, h, c)); tiles.append((w, h, a)); print('%-44s alpha 0 in %d of %d texels' % (os.path.basename(f), zero, w * h))
if not tiles: sys.exit('no tiles')
cols = min(4, len(tiles)); tw = max(t[0] for t in tiles); th = max(t[1] for t in tiles); rows = (len(tiles) + cols - 1) // cols
W, H = cols * (tw + 4), rows * (th + 4); img = bytearray(b'\x30' * (W * H * 3))
for n, (w, h, px) in enumerate(tiles):
    ox, oy = (n % cols) * (tw + 4) + 2, (n // cols) * (th + 4) + 2
    for y in range(h): img[((oy + y) * W + ox) * 3:((oy + y) * W + ox + w) * 3] = px[y * w * 3:(y + 1) * w * 3]
raw = b''.join(b'\x00' + bytes(img[y * W * 3:(y + 1) * W * 3]) for y in range(H))
def ch(t, d): return struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d) & 0xffffffff)
open(out, 'wb').write(b'\x89PNG\r\n\x1a\n' + ch(b'IHDR', struct.pack('>IIBBBBB', W, H, 8, 2, 0, 0, 0)) + ch(b'IDAT', zlib.compress(raw, 6)) + ch(b'IEND', b''))
