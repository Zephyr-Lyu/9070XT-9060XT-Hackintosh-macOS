#!/usr/bin/python3
# chans.py <out.png> <file.raw>...: every frame-dump file as four grey tiles: R, G, B, A (values clamped to 0..1, no gamma)
import sys, struct, zlib, re, os
out, files = sys.argv[1], sys.argv[2:]; tiles = []
for f in files:
    m = re.search(r'-(\d+)x(\d+)\.raw$', f)
    if not m: continue
    w, h = int(m.group(1)), int(m.group(2)); b = open(f, 'rb').read()
    if len(b) < w * h * 8: continue
    v = struct.unpack('<%de' % (w * h * 4), b[:w * h * 8])
    for k in range(4):
        px = bytearray(w * h * 3)
        for i in range(w * h):
            x = v[i * 4 + k]; g = 0 if not (x == x) or x < 0 else (255 if x > 1 else int(255 * x + 0.5)); px[i * 3:i * 3 + 3] = bytes((g, g, g))
        tiles.append((w, h, px))
    print(os.path.basename(f))
cols = 4; tw = max(t[0] for t in tiles); th = max(t[1] for t in tiles); rows = (len(tiles) + cols - 1) // cols
W, H = cols * (tw + 4), rows * (th + 4); img = bytearray(b'\x30' * (W * H * 3))
for n, (w, h, px) in enumerate(tiles):
    ox, oy = (n % cols) * (tw + 4) + 2, (n // cols) * (th + 4) + 2
    for y in range(h): img[((oy + y) * W + ox) * 3:((oy + y) * W + ox + w) * 3] = px[y * w * 3:(y + 1) * w * 3]
raw = b''.join(b'\x00' + bytes(img[y * W * 3:(y + 1) * W * 3]) for y in range(H))
def ch(t, d): return struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d) & 0xffffffff)
open(out, 'wb').write(b'\x89PNG\r\n\x1a\n' + ch(b'IHDR', struct.pack('>IIBBBBB', W, H, 8, 2, 0, 0, 0)) + ch(b'IDAT', zlib.compress(raw, 6)) + ch(b'IEND', b''))
