#!/usr/bin/python3
# frame.py <index.txt> [first drawable pass number]: prints one frame of a frame dump: every pass with its outputs and inputs
import re, collections, sys
rows = []
for l in open(sys.argv[1]):
    m = re.match(r'p(\d+) cb=(\S+) label=(.*?) att=(\w)(\d+) tex=(\S+) (\d+)x(\d+) pf=(\d+) level=(\d+) slice=(\d+) \| min (.*?) \| max (.*?) \| mean (.*?) \| nan/inf (\d+)', l)
    if not m: continue
    rows.append(dict(seq=int(m.group(1)), cb=m.group(2)[-5:], label=m.group(3), kind=m.group(4), idx=int(m.group(5)), tex=m.group(6)[-6:], w=int(m.group(7)), h=int(m.group(8)), pf=int(m.group(9)),
                     mx=[float(x) for x in m.group(13).split()], mean=[float(x) for x in m.group(14).split()], bad=int(m.group(15))))
rows.sort(key=lambda r: r['seq'])
print('dumps', len(rows), 'kinds', dict(collections.Counter(r['kind'] for r in rows)))
passes = []; cur = None
for r in rows:
    key = (r['cb'], r['label'])
    new = cur is None or cur['key'] != key
    if not new and r['kind'] == 'a' and any(x['kind'] != 'a' for x in cur['rows']): new = True
    if not new and r['kind'] == 'a' and r['idx'] <= cur['rows'][-1]['idx'] and cur['rows'][-1]['kind'] == 'a': new = True
    if not new and r['kind'] == 'c' and r['idx'] <= cur['rows'][-1]['idx']: new = True
    if new: cur = {'key': key, 'rows': []}; passes.append(cur)
    cur['rows'].append(r)
print('passes', len(passes))
def short(lbl):
    p = lbl.split(':'); name = p[1] if len(p) > 1 else ''
    name = re.sub(r'^(fragment|kernel|vertex|geometry)_main_', '', name)[:17]
    return p[0] + ':' + name + ((' draws=' + p[2].split('=')[1]) if len(p) > 2 else '')
def val(r): return '%s%-2d %s %4dx%-4d pf%-3d mean %.3g %.3g %.3g a %.2g  max %.3g%s' % (r['kind'], r['idx'], r['tex'], r['w'], r['h'], r['pf'], r['mean'][0], r['mean'][1], r['mean'][2], r['mean'][3], max(r['mx'][:3]), ' NAN%d' % r['bad'] if r['bad'] else '')
idx81 = [i for i, p in enumerate(passes) if any(r['kind'] == 'a' and r['pf'] in (81, 80) for r in p['rows'])]
print('drawable passes at', idx81[:8])
k = int(sys.argv[2]) if len(sys.argv) > 2 else 1
a, b = (idx81[k], idx81[k + 1] + 1) if len(idx81) > k + 1 else (0, min(len(passes), 40))
for p in passes[a:b]:
    print('%s  [cb %s]' % (short(p['key'][1]), p['key'][0]))
    for r in p['rows']: print('      ' + val(r))
