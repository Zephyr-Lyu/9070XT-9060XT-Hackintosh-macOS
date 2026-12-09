#!/usr/bin/python3
# passtime.py <passtime.txt> [bucket seconds]: GPU time per pass label from the driver's pass-timing mode (Metal 150), per time bucket
# (the GPU clock of each pass's start, 10 ns ticks). Prints, for every bucket: passes, summed GPU time, and the labels that took the most.
import sys, re, collections
bucket = float(sys.argv[2]) if len(sys.argv) > 2 else 20.0
rows = []
for l in open(sys.argv[1], errors='replace'):
    m = re.match(r'cb=(\S+) ns=(\d+) ticks=(\d+) start=(\d+) (.*)', l.strip())
    if m: rows.append((int(m.group(4)) * 1e-8, int(m.group(2)) * 1e-6, m.group(1), m.group(5)))
if not rows: sys.exit('no rows')
t0 = min(r[0] for r in rows)
def short(lb):
    m = re.match(r'R:([^|]*)\|([^:]*):draws=(\d+):(\d+x\d+)', lb)
    if m: return 'R %s|%s %s' % (m.group(1)[:34], m.group(2)[:22], m.group(4))
    return lb[:60]
# episodes: one per arming of the flag (a gap of more than `bucket` seconds / 10 between two passes starts a new one)
rows.sort(); eps = [[rows[0]]]
for r in rows[1:]:
    if r[0] - eps[-1][-1][0] > bucket / 10.0: eps.append([])
    eps[-1].append(r)
for ep in eps:
    span = ep[-1][0] - ep[0][0]; tot = sum(r[1] for r in ep); cbs = len(set(r[2] for r in ep))
    frames = sum(1 for r in ep if 'FERAL_blit' in r[3]) or 1
    print('== t=%6.1f s: %d passes, %d command buffers, %d frames in %.2f s (%.1f FPS); GPU busy %.0f ms = %.0f%% of the time, %.1f ms GPU per frame' % (ep[0][0] - t0, len(ep), cbs, frames, span, frames / span if span > 0 else 0, tot, 100 * tot / (span * 1000) if span > 0 else 0, tot / frames))
    agg = collections.defaultdict(lambda: [0.0, 0, 0.0])
    for t, ms, cb, lb in ep: a = agg[short(lb)]; a[0] += ms; a[1] += 1; a[2] = max(a[2], ms)
    for lb, (ms, n, mx) in sorted(agg.items(), key=lambda kv: -kv[1][0])[:int(sys.argv[3]) if len(sys.argv) > 3 else 6]:
        print('   %5.1f%% %8.1f ms  n %5d  avg %7.3f ms  max %7.2f ms  %s' % (100 * ms / tot, ms, n, ms / n, mx, lb))
