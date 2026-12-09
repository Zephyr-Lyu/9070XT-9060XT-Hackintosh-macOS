#!/usr/bin/python3
# spvuse.py <file.spv>: what a SPIR-V module really uses: every resource variable (set / binding, kind) with the number of times it is
# sampled, fetched, read or written, the samplers used with it, and the number of OpKill (discard) instructions.
import struct, sys, collections
b = open(sys.argv[1], 'rb').read(); w = struct.unpack('<%dI' % (len(b) // 4), b)
i = 5; ins = []
while i < len(w):
    op, n = w[i] & 0xffff, w[i] >> 16
    if n == 0: break
    ins.append((op, w[i + 1:i + n])); i += n
bind = {}; sset = {}; names = {}; ptr = {}; types = {}; var = {}; src = {}
def s(words):
    bs = b''.join(struct.pack('<I', x) for x in words); return bs.split(b'\0')[0].decode('utf8', 'replace')
for op, a in ins:
    if op == 5: names[a[0]] = s(a[1:])
    elif op == 71:
        if a[1] == 33: bind[a[0]] = a[2]
        elif a[1] == 34: sset[a[0]] = a[2]
    elif op == 25: types[a[0]] = 'image%s%s' % ({0: '1D', 1: '2D', 2: '3D', 3: 'Cube', 5: 'Buf', 6: 'Subpass'}.get(a[2], '?'), ' array' if a[4] else '') + (' storage' if a[6] == 2 else '')
    elif op == 26: types[a[0]] = 'sampler'
    elif op == 27: types[a[0]] = 'sampled ' + types.get(a[1], '?')
    elif op == 30: types[a[0]] = 'struct'
    elif op in (28, 29): types[a[0]] = types.get(a[1], '?') + '[]'
    elif op == 32: ptr[a[0]] = a[2]
    elif op == 59: var[a[1]] = types.get(ptr.get(a[0]), '?')
use = collections.defaultdict(collections.Counter); samp_with = collections.defaultdict(set); kills = 0
for op, a in ins:
    if op in (61, 65, 66):   # OpLoad / OpAccessChain / OpInBoundsAccessChain: result <- base
        base = a[2]; src[a[1]] = src.get(base, base)
    elif op == 86:   # OpSampledImage: result <- image, sampler
        im, sm = src.get(a[2], a[2]), src.get(a[3], a[3]); src[a[1]] = im; samp_with[im].add(sm); use[sm]['used as sampler'] += 1
    elif op == 100: src[a[1]] = src.get(a[2], a[2])   # OpImage
    elif 87 <= op <= 98: use[src.get(a[2], a[2])]['sample'] += 1
    elif op == 95 or op == 98: pass
    elif op == 99: use[src.get(a[0], a[0])]['write'] += 1   # OpImageWrite has no result
    elif 103 <= op <= 107: use[src.get(a[2], a[2])]['query'] += 1
    elif op in (252, 4416): kills += 1
for op, a in ins:
    if op == 95: pass
print('discards (OpKill / OpTerminateInvocation): %d' % kills)
for v in sorted(var, key=lambda v: (sset.get(v, 99), bind.get(v, 9999))):
    if v not in bind: continue
    u = use.get(v, {}); sm = sorted(bind.get(x, -1) for x in samp_with.get(v, ()))
    print('binding %-4d %-22s %-34s %s%s' % (bind[v], var[v], names.get(v, ''), ', '.join('%s x%d' % kv for kv in sorted(u.items())) or ('-' if 'image' in var[v] or 'sampler' in var[v] else ''), (' with sampler binding(s) %s' % sm) if sm else ''))
