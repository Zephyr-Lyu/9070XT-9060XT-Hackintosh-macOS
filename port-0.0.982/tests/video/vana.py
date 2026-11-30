#!/usr/bin/python3
# vana.py <prefix.sig>: per-frame analysis of a recording: repeats (frame equals the one before), jump-backs (frame is much closer to the
# frame two or three back than to the one before), and the motion level.
import sys, struct
b = open(sys.argv[1], 'rb').read(); n = struct.unpack('<I', b[:4])[0]; S = 96 * 54; rec = 8 + S
fr = [(struct.unpack('<d', b[4 + i * rec:12 + i * rec])[0], b[12 + i * rec:4 + (i + 1) * rec]) for i in range(n)]
def D(a, c): return sum(abs(x - y) for x, y in zip(fr[a][1], fr[c][1])) / S
d1 = [0.0] + [D(i, i - 1) for i in range(1, n)]
rep = [i for i in range(1, n) if d1[i] < 0.15]
jb = []
for i in range(3, n):
    if d1[i] < 0.6: continue
    for k in (2, 3):
        dk = D(i, i - k)
        if dk < 0.35 * d1[i] and dk < 0.35 * D(i - 1, i - k): jb.append((i, k, round(d1[i], 2), round(dk, 2)))
print('frames', n, 'duration %.2f s' % (fr[-1][0] - fr[0][0]), 'median step %.1f ms' % (sorted(fr[i][0] - fr[i - 1][0] for i in range(1, n))[n // 2] * 1000))
sd = sorted(d1[1:]); print('frame-to-frame change: median %.2f, 90%% %.2f, max %.2f (grey levels, 0..255)' % (sd[len(sd) // 2], sd[int(len(sd) * 0.9)], sd[-1]))
print('repeated frames (change < 0.15):', len(rep), '->', rep[:40])
# runs of repeats = freezes
runs = []; 
for i in rep:
    if runs and runs[-1][1] == i - 1: runs[-1][1] = i
    else: runs.append([i, i])
print('freezes (runs of repeats):', [(a, c - a + 1) for a, c in runs if c - a + 1 >= 2][:30])
print('jump-backs (frame, how far back, change to previous, change to the older one):', jb[:40], 'count', len(jb))
# per second: mean change, repeats
for s0 in range(0, int(fr[-1][0]) + 1, 2):
    idx = [i for i in range(1, n) if s0 <= fr[i][0] < s0 + 2]
    if idx: print('  %2d..%2d s: frames %3d, mean change %.2f, repeats %d, big changes(>3x median) %d' % (s0, s0 + 2, len(idx), sum(d1[i] for i in idx) / len(idx), sum(1 for i in idx if d1[i] < 0.15), sum(1 for i in idx if d1[i] > 3 * sd[len(sd) // 2])))
