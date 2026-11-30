#!/usr/bin/python3
# ppm2png.py <out.png> <cols> <file.ppm>...: contact sheet of binary PPM files (all the same size)
import sys, struct, zlib
out, cols, files = sys.argv[1], int(sys.argv[2]), sys.argv[3:]
tiles = []
for f in files:
    b = open(f, 'rb').read(); p = b.split(b'\n', 3); w, h = map(int, p[1].split()); tiles.append((w, h, p[3]))
w, h = tiles[0][0], tiles[0][1]; rows = (len(tiles) + cols - 1) // cols; W, H = cols * (w + 4), rows * (h + 4); img = bytearray(b'\x30' * (W * H * 3))
for n, (tw, th, px) in enumerate(tiles):
    ox, oy = (n % cols) * (w + 4) + 2, (n // cols) * (h + 4) + 2
    for y in range(h): img[((oy + y) * W + ox) * 3:((oy + y) * W + ox + w) * 3] = px[y * w * 3:(y + 1) * w * 3]
raw = b''.join(b'\x00' + bytes(img[y * W * 3:(y + 1) * W * 3]) for y in range(H))
def chunk(t, d): return struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d) & 0xffffffff)
open(out, 'wb').write(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', W, H, 8, 2, 0, 0, 0)) + chunk(b'IDAT', zlib.compress(raw, 6)) + chunk(b'IEND', b''))
print('wrote', out, W, H)
