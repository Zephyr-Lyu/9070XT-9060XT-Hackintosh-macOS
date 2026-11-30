#!/usr/bin/python3
# spvcanon.py <a.spv> <b.spv>: prototype of the position canonicaliser (Metal 173): prints, for each module, the structural hash of the value
# stored to the Position built-in when every chain of float additions is taken as an unordered sum, and the flattened leaves of the top chain.
import struct, sys, hashlib
def H(*a): return int.from_bytes(hashlib.sha256(repr(a).encode()).digest()[:8], 'little')
def load(p):
    b = open(p, 'rb').read(); w = struct.unpack('<%dI' % (len(b) // 4), b); i = 5; ins = []
    while i < len(w):
        n = w[i] >> 16; ins.append(w[i:i + n]); i += n
    return w[3], ins
LIT = {79: 2, 81: 1, 82: 2}   # opcode -> number of id operands before the literals (VectorShuffle, CompositeExtract, CompositeInsert)
COMM = {133, 132, 128, 148, 199, 197, 198, 164, 165, 166, 167}
def analyse(p):
    bound, ins = load(p); d = {}; deco = {}; mdeco = {}; store = {}; pos = None
    for o in ins:
        op = o[0] & 0xffff
        if op == 71: deco.setdefault(o[1], []).append(tuple(o[2:]))
        if op == 72: mdeco.setdefault(o[1], []).append(tuple(o[2:]))
        if op == 71 and o[2] == 11 and o[3] == 0: pos = o[1]
        if op in (19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33): d[o[1]] = o       # types: result at word 1
        elif op in (1, 43, 44, 46, 41, 42, 59, 61, 65, 66, 79, 80, 81, 82, 83, 12, 245, 55, 57) or (len(o) > 2 and (86 <= op <= 215)): d[o[2]] = o
        if op == 62: store[o[1]] = o[2]
    memo = {}; busy = set()
    def flat(i, out):
        o = d.get(i)
        if o and (o[0] & 0xffff) == 129: flat(o[3], out); flat(o[4], out)
        else: out.append(i)
        return out
    def h(i):
        if i in memo: return memo[i]
        if i in busy: return H('cycle')
        o = d.get(i)
        if o is None: return H('?', i)
        busy.add(i); op = o[0] & 0xffff
        if op in (21, 22): r = H('t', op, o[2])
        elif op == 23: r = H('tv', h(o[2]), o[3])
        elif op == 32: r = H('ptr', o[2], h(o[3]))
        elif op == 24: r = H('mat', h(o[2]), o[3])
        elif op in (28, 29, 30, 33): r = H('ty', op, tuple(h(x) for x in o[2:]))
        elif op in (19, 20, 25, 26, 27, 31): r = H('ty', op, tuple(o[2:]))
        elif op == 43: r = H('c', h(o[1]), tuple(o[3:]))
        elif op in (44, 46, 41, 42): r = H('cc', op, h(o[1]), tuple(h(x) for x in o[3:]))
        elif op == 59: r = H('var', o[3], tuple(sorted(deco.get(i, []))))
        elif op == 129: r = H('sum', h(o[1]), tuple(sorted(h(x) for x in flat(i, []))))
        elif op == 61: r = H('load', h(o[1]), h(o[3]))
        elif op == 1: r = H('undef', h(o[1]))
        elif op == 12: r = H('ext', h(o[1]), o[4], tuple(h(x) for x in o[5:]))
        elif op == 245: r = H('phi', h(o[1]), tuple(sorted(h(o[k]) for k in range(3, len(o), 2))))
        elif op in LIT: k = LIT[op]; r = H('op', op, h(o[1]), tuple(h(x) for x in o[3:3 + k]), tuple(o[3 + k:]))
        else:
            ch = [h(x) for x in o[3:]]
            r = H('op', op, h(o[1]), tuple(sorted(ch)) if op in COMM else tuple(ch))
        busy.discard(i); memo[i] = r; return r
    root = store.get(pos)
    # look through CompositeExtract(CompositeInsert(...)) to the inserted value
    def res(i):
        o = d.get(i)
        if o and (o[0] & 0xffff) == 81 and len(o) == 5:
            c = d.get(o[3]); idx = o[4]
            while c and (c[0] & 0xffff) == 82:
                if len(c) == 6 and c[5] == idx: return res(c[3])
                c = d.get(c[4])
        return i
    root = res(root)
    leaves = flat(root, [])
    n_add = sum(1 for o in ins if (o[0] & 0xffff) == 129)
    return pos, root, h(root), [(l, d[l][0] & 0xffff if l in d else None, '%016x' % h(l)) for l in leaves], n_add
for p in sys.argv[1:]:
    pos, root, hr, leaves, n = analyse(p)
    print(p.split('/')[-1][:16], 'position var %%%s root %%%s hash %016x; %d float additions in the module; top chain:' % (pos, root, hr, n))
    for l in sorted(leaves, key=lambda t: t[2]): print('    leaf %%%d op %s hash %s' % l)
