#!/usr/bin/python3
# probeseq.py <dump dir> <cb suffix> [texture suffix]: the pixel-probe dumps (label D:...) of one command buffer in order: for every draw,
# how many pixels of the rectangle it changed and how many pure-black pixels the rectangle holds afterwards. Draws that change nothing are left out.
import re, sys, struct, os
d, cb = sys.argv[1], sys.argv[2]; tex = sys.argv[3] if len(sys.argv) > 3 else ''
rows = []
for l in open(d + '/index.txt'):
    m = re.match(r'p(\d+) cb=(\S+) label=D:(\S+?)\|(\S+?):draw=(\d+) att=a0 tex=(\S+) (\d+)x(\d+) pf=(\d+)', l)
    if m and m.group(2).endswith(cb) and m.group(6).endswith(tex): rows.append(m.groups())
rows.sort(key=lambda r: int(r[0]))
files = {f[:6]: f for f in os.listdir(d) if f.endswith('.raw')}
prev = None
for r in rows:
    f = files.get('p' + r[0])
    if not f: continue
    m = re.search(r'-(\d+)x(\d+)\.raw$', f); w, h = int(m.group(1)), int(m.group(2)); b = open(d + '/' + f, 'rb').read()
    if len(b) < w * h * 8: continue
    px = [b[i * 8:i * 8 + 6] for i in range(w * h)]
    black = sum(1 for p in px if p == b'\0\0\0\0\0\0')
    ch = sum(1 for a, c in zip(px, prev)) if False else (sum(1 for a, c in zip(px, prev) if a != c) if prev and len(prev) == len(px) else -1)
    if ch != 0: print('p%s draw %-4s changed %6d black %6d  %s | %s' % (r[0], r[4], ch, black, re.sub(r'fragment_main_', '', r[2])[:35], re.sub(r'vertex_main_', '', r[3])[:17]))
    prev = px
