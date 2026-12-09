#!/usr/bin/python3
# framecmp.py <dump dir> <good frame no> <bad frame no>: splits a frame dump (index.txt + raw files) into frames at the final blit to the
# drawable and prints, pass by pass (attachments only, in order), the mean of the good and of the bad frame.
import re, sys, collections
d, gi, bi = sys.argv[1], int(sys.argv[2]), int(sys.argv[3])
rows = []
for l in open(d + '/index.txt', errors='replace'):
    m = re.match(r'p(\d+) cb=(\S+) label=(.*?) att=(\w)(\d+) tex=(\S+) (\d+)x(\d+) pf=(\d+) level=(\d+) slice=(\d+) \| min (.*?) \| max (.*?) \| mean (.*?) \| nan/inf (\d+)', l)
    if m: rows.append(dict(seq=int(m.group(1)), label=m.group(3), kind=m.group(4), idx=int(m.group(5)), tex=m.group(6)[-6:], w=int(m.group(7)), h=int(m.group(8)), pf=int(m.group(9)), mean=[float(x) for x in m.group(14).split()], mx=[float(x) for x in m.group(13).split()], bad=int(m.group(15))))
rows.sort(key=lambda r: r['seq'])
frames = [[]]
for r in rows:
    frames[-1].append(r)
    if 'FERAL_blit' in r['label'] and r['kind'] == 'a': frames.append([])
print('frames in the dump:', len(frames) - 1, 'final means:', ['%.4f' % f[-1]['mean'][0] for f in frames[:-1]])
def key(r):
    lb = re.sub(r'(fragment_main_|vertex_main_|postgs_geometry_main_)', '', r['label']); lb = re.sub(r'_[0-9a-f]{8}_[0-9a-f]{8}_[0-9a-f]{8}', '', lb); lb = re.sub(r':draws=\d+', '', lb)
    return (lb[:30], r['kind'], r['idx'], r['w'], r['h'], r['pf'])
def table(f): 
    o = collections.OrderedDict()
    for r in f: o.setdefault(key(r), []).append(r)
    return o
g, b = table(frames[gi]), table(frames[bi])
print('good frame %d: %d dumps, bad frame %d: %d dumps' % (gi, len(frames[gi]), bi, len(frames[bi])))
for k, v in g.items():
    if k[1] != 'a': continue
    gm = sum(v[-1]['mean'][:3]) / 3; bv = b.get(k)
    if not bv: print('%-30s a%d %4dx%-4d pf%-3d good %9.4f | bad ABSENT' % (k[0], k[2], k[3], k[4], k[5], gm)); continue
    bm = sum(bv[-1]['mean'][:3]) / 3; rel = abs(gm - bm) / max(abs(gm), abs(bm), 1e-5)
    print('%-30s a%d %4dx%-4d pf%-3d good %9.4f (p%05d) | bad %9.4f (p%05d) max %.3g nan %d %s' % (k[0], k[2], k[3], k[4], k[5], gm, v[-1]['seq'], bm, bv[-1]['seq'], max(bv[-1]['mx'][:3]), bv[-1]['bad'], '  <<<< %.0f%%' % (100 * rel) if rel > 0.25 else ''))
