#!/usr/bin/python3
# fdcrop.py <out.png> <x0> <y0> <x1> <y1> <scale> <file.raw>...: the same rectangle (in dump pixels) of several frame-dump files, enlarged
# by an integer factor (nearest), side by side; every tile exposed by its own 99.5th percentile. For looking at one object through the passes.
import sys, struct, zlib, re, os
out = sys.argv[1]; x0, y0, x1, y1, sc = (int(a) for a in sys.argv[2:7]); files = sys.argv[7:]; tiles = []
for f in files:
    m = re.search(r'-(\d+)x(\d+)\.raw$', f)
    if not m: continue
    w, h = int(m.group(1)), int(m.group(2)); b = open(f, 'rb').read()
    if len(b) < w * h * 8: continue
    v = struct.unpack('<%de' % (w * h * 4), b[:w * h * 8])
    ok = lambda x: x == x and abs(x) < 6.5e4
    cw, chh = min(x1, w) - x0, min(y1, h) - y0
    if cw <= 0 or chh <= 0: continue
    vals = [v[((y0 + y) * w + x0 + x) * 4 + c] for y in range(chh) for x in range(cw) for c in range(3)]
    lum = sorted(abs(a) for a in vals if ok(a)); p = lum[int(len(lum) * 0.995)] if lum else 1.0; k = 1.0 / p if p > 0 else 1.0
    px = bytearray(cw * sc * chh * sc * 3)
    for y in range(chh):
        row = bytearray()
        for x in range(cw):
            t = bytearray(3)
            for c in range(3):
                a = v[((y0 + y) * w + x0 + x) * 4 + c]
                if not ok(a): t = bytearray(b'\xff\x00\xff'); break
                a = min(1.0, abs(a) * k); t[c] = int(255 * (a ** (1 / 2.2)) + 0.5)
            row += bytes(t) * sc
        for r in range(sc): px[(y * sc + r) * cw * sc * 3:(y * sc + r + 1) * cw * sc * 3] = row
    tiles.append((cw * sc, chh * sc, px)); print('%-44s level %.4g' % (os.path.basename(f), p))
if not tiles: sys.exit('no tiles')
tw = max(t[0] for t in tiles); th = max(t[1] for t in tiles); W, H = len(tiles) * (tw + 4), th + 4; img = bytearray(b'\x30' * (W * H * 3))
for n, (w, h, px) in enumerate(tiles):
    ox = n * (tw + 4) + 2
    for y in range(h): img[((2 + y) * W + ox) * 3:((2 + y) * W + ox + w) * 3] = px[y * w * 3:(y + 1) * w * 3]
raw = b''.join(b'\x00' + bytes(img[y * W * 3:(y + 1) * W * 3]) for y in range(H))
def ch(t, d): return struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d) & 0xffffffff)
open(out, 'wb').write(b'\x89PNG\r\n\x1a\n' + ch(b'IHDR', struct.pack('>IIBBBBB', W, H, 8, 2, 0, 0, 0)) + ch(b'IDAT', zlib.compress(raw, 6)) + ch(b'IEND', b''))
