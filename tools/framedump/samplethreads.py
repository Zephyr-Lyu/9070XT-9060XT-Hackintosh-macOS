#!/usr/bin/python3
# samplethreads.py <sample.txt> [thread name substring ...]: for the busiest threads of a `sample` report (or the named ones): samples
# waiting (semaphore / condition / mach_msg at the top of the stack), the largest inclusive driver / Vulkan / CoreAnimation symbols and
# the largest self-time symbols.
import re, sys
lines = open(sys.argv[1], errors='replace').read().split('\n'); want = sys.argv[2:]
idx = [i for i, l in enumerate(lines) if re.match(r'\s+\d+ Thread_', l)]
endall = next((i for i, l in enumerate(lines) if l.startswith('Total number in stack')), len(lines))
WAIT = ('semaphore_wait_trap', 'semaphore_timedwait_trap', '__psynch_cvwait', 'mach_msg2_trap', '__workq_kernreturn', '__semwait_signal', 'kevent', '__select', '__ulock_wait', 'semaphore_wait_signal_trap')
out = []
for n, s in enumerate(idx):
    e = idx[n + 1] if n + 1 < len(idx) else endall
    m = re.match(r'\s+(\d+) Thread_(\S+)(.*)', lines[s]); tot = int(m.group(1)); name = (m.group(3).strip(': ') or m.group(2))[:40]
    nodes = []
    for l in lines[s + 1:e]:
        m = re.match(r'^([\s+!:|]*)(\d+) (.+?)  \(in (.+?)\)', l)
        if m: nodes.append((len(m.group(1)), int(m.group(2)), m.group(3)[:90], m.group(4)))
    selft = {}; inc = {}
    for i, (d, c, sym, lib) in enumerate(nodes):
        ch = 0; j = i + 1
        while j < len(nodes) and nodes[j][0] > d:
            if nodes[j][0] == d + 2: ch += nodes[j][1]
            j += 1
        selft[sym] = selft.get(sym, 0) + c - ch; inc[sym] = max(inc.get(sym, 0), c)
    wait = sum(v for k, v in selft.items() if k in WAIT)
    out.append((tot - wait, tot, name, selft, inc))
out.sort(key=lambda x: -x[0])
for busy, tot, name, selft, inc in out:
    if want and not any(w in name for w in want): continue
    if not want and busy < tot * 0.05: continue
    print('== %-40s busy %4.0f%% (%d of %d samples)' % (name, 100.0 * busy / tot, busy, tot))
    top = sorted(((v, k) for k, v in inc.items() if (k.startswith('-[N48') or k.startswith('n48') or k.startswith('vk') or 'CAMetalLayer' in k or 'CTaskQueue' in k or k.startswith('radv_')) and v >= tot * 0.03), reverse=True)[:12]
    for v, k in top: print('     incl %5.1f%%  %s' % (100.0 * v / tot, k))
    st = sorted(((v, k) for k, v in selft.items() if k not in WAIT and v >= tot * 0.01), reverse=True)[:10]
    for v, k in st: print('     self %5.1f%%  %s' % (100.0 * v / tot, k))
