#!/usr/bin/python3
# crows.py <index.txt> [kind]: the dumps of one kind (default c: textures bound to compute encoders) in order, one line each: seq, command buffer, kernel, slot, texture, size, format, slice, mean, NaN count
import re, sys
k = sys.argv[2] if len(sys.argv) > 2 else 'c'; rows = []
for l in open(sys.argv[1]):
    m = re.match(r'p(\d+) cb=(\S+) label=(\S+) att=(\w)(\d+) tex=(\S+) (\d+)x(\d+) pf=(\d+) level=(\d+) slice=(\d+) \| min (.*?) \| max (.*?) \| mean (.*?) \| nan/inf (\d+)', l)
    if m and m.group(4) in k: rows.append(m.groups())
rows.sort(key=lambda r: int(r[0]))
for r in rows:
    lb = re.sub(r'(kernel|fragment|vertex|geometry)_main_', '', r[2].split('|')[0])[:20]
    print('%5s %s %-20s %s%-3s %s %4sx%-4s pf%-3s z%-3s mean %-28s nan %s' % (r[0], r[1][-5:], lb, r[3], r[4], r[5][-6:], r[6], r[7], r[8], r[10], ' '.join('%.3g' % float(x) for x in r[13].split()), r[14]))
