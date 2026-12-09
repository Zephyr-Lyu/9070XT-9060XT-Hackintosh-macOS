#!/usr/bin/python3
# spvcanon3.py <in.spv> <out.spv>: prototype of the Position canonicaliser as a real rewrite (what Metal 174 does in C). In everything that
# feeds the value stored to the Position built-in: every chain of float additions is rebuilt as one left-to-right sum whose terms are ordered
# by a structural per-component hash, and every dot product becomes explicit products summed in that order. Two vertex functions that
# compute the same position with their additions in a different order then execute the same sequence of operations.
import struct, sys, hashlib
def H(*a): return int.from_bytes(hashlib.sha256(repr(a).encode()).digest()[:8], 'little')
def canon(src, dst):
    b = open(src, 'rb').read(); w = list(struct.unpack('<%dI' % (len(b) // 4), b)); hdr = w[:5]; i = 5; ins = []
    while i < len(w):
        n = w[i] >> 16; ins.append(list(w[i:i + n])); i += n
    d = {}; deco = {}; store = {}; pos = None
    for o in ins:
        op = o[0] & 0xffff
        if op == 71: deco.setdefault(o[1], []).append(tuple(o[2:]))
        if op == 71 and o[2] == 11 and o[3] == 0: pos = o[1]
        if 19 <= op <= 33: d[o[1]] = o
        elif op in (1, 41, 42, 43, 44, 46, 55, 57, 59, 61, 65, 66, 79, 80, 81, 82, 83, 12, 245) or (len(o) > 2 and 86 <= op <= 215): d[o[2]] = o
        if op == 62: store[o[1]] = o[2]
    if pos is None or pos not in store: return 'no position store'
    def width(t):
        o = d.get(t); return o[3] if o and (o[0] & 0xffff) == 23 else 1
    def tw(i): o = d.get(i); return width(o[1]) if o else 1
    sm = {}; cm = {}; busy = set()
    def hs(i):
        if i in sm: return sm[i]
        o = d.get(i)
        if o is None: return H('?')
        op = o[0] & 0xffff
        if op in (21, 22): r = H('t', op, o[2])
        elif op == 23: r = H('tv', hs(o[2]), o[3])
        elif op == 32: r = H('ptr', o[2], hs(o[3]))
        elif op == 24: r = H('mat', hs(o[2]), o[3])
        elif op in (28, 29, 30, 33): r = H('ty', op, tuple(hs(x) for x in o[2:]))
        elif 19 <= op <= 33: r = H('ty', op, tuple(o[2:]))
        elif op == 59: r = H('var', o[3], tuple(sorted(deco.get(i, []))))
        elif op in (65, 66): r = H('ac', hs(o[3]), tuple(hc(x, 0) for x in o[4:]))
        else: r = H('v', tuple(hc(i, k) for k in range(tw(i))))
        sm[i] = r; return r
    def flat(i, out):
        o = d.get(i)
        if o and (o[0] & 0xffff) == 129: flat(o[3], out); flat(o[4], out)
        else: out.append(i)
        return out
    def hc(i, k):
        key = (i, k)
        if key in cm: return cm[key]
        if key in busy: return H('cycle')
        o = d.get(i)
        if o is None: return H('?')
        busy.add(key); op = o[0] & 0xffff
        if op == 43: r = H('zero') if not any(o[3:]) else H('c', hs(o[1]), tuple(o[3:]))
        elif op == 44: r = hc(o[3 + k], 0) if 3 + k < len(o) else H('?')
        elif op == 46: r = H('zero')
        elif op in (41, 42): r = H('bool', op)
        elif op == 1: r = H('undef')
        elif op == 61: r = H('load', hs(o[3]), k)
        elif op == 79:
            c = o[5 + k]; n1 = tw(o[3]); r = H('undef') if c == 0xffffffff else (hc(o[3], c) if c < n1 else hc(o[4], c - n1))
        elif op == 80:
            r = H('?'); acc = 0
            for x in o[3:]:
                n = tw(x)
                if k < acc + n: r = hc(x, k - acc); break
                acc += n
        elif op == 81: r = hc(o[3], o[4]) if len(o) == 5 and tw(o[3]) > 1 else H('ex', hs(o[3]), tuple(o[4:]), k)
        elif op == 82: r = (hc(o[3], 0) if o[5] == k else hc(o[4], k)) if len(o) == 6 else H('ins', k)
        elif op == 129: r = H('sum', tuple(sorted(hc(x, k) for x in flat(i, []))))
        elif op == 133: r = H('mul', tuple(sorted((hc(o[3], k), hc(o[4], k)))))
        elif op == 142: r = H('mul', tuple(sorted((hc(o[3], k), hc(o[4], 0)))))
        elif op == 148: r = H('sum', tuple(sorted(H('mul', tuple(sorted((hc(o[3], j), hc(o[4], j))))) for j in range(tw(o[3])))))
        elif op == 12: r = H('ext', o[4], tuple(hc(x, k if tw(x) > 1 else 0) for x in o[5:]))
        elif op == 245:
            hv = sorted(set(hc(o[j], k) for j in range(3, len(o), 2))); r = hv[0] if len(hv) == 1 else H('phi', tuple(hv))
        elif op == 169: r = H('sel', hc(o[3], k if tw(o[3]) > 1 else 0), hc(o[4], k), hc(o[5], k))
        elif op == 55: r = H('param', hs(o[1]))
        else:
            ch = [hc(x, k if tw(x) > 1 else 0) for x in o[3:]]
            r = H('op', op, tuple(sorted(ch)) if op in (128, 132, 197, 198, 199, 164, 165, 166, 167, 170, 171, 180, 182) else tuple(ch))   # commutative integer / logical ops
        busy.discard(key); cm[key] = r; return r
    def res(i):
        o = d.get(i)
        if o and (o[0] & 0xffff) == 81 and len(o) == 5 and tw(o[3]) == 1:
            c = d.get(o[3]); idx = o[4]
            while c and (c[0] & 0xffff) == 82:
                if len(c) == 6 and c[5] == idx: return res(c[3])
                c = d.get(c[4])
        return i
    root = res(store[pos])
    # everything the position depends on (ids reached through operands; stops at loads)
    reach = set(); stack = [root]
    while stack:
        x = stack.pop()
        if x in reach or x not in d: continue
        reach.add(x); o = d[x]; op = o[0] & 0xffff
        if op in (61, 43, 44, 46, 59, 1) or 19 <= op <= 33: continue
        ops = o[3:]
        if op == 79: ops = o[3:5]
        elif op == 81: ops = o[3:4]
        elif op == 82: ops = o[3:5]
        elif op == 12: ops = o[5:]
        elif op == 245: ops = o[3::2]
        stack.extend(ops)
    bound = hdr[3]
    def new():
        nonlocal bound; bound += 1; return bound - 1
    f32 = next(o[1] for o in ins if (o[0] & 0xffff) == 22 and o[2] == 32)
    out = []; nsum = ndot = 0
    for o in ins:
        op = o[0] & 0xffff
        if op == 129 and o[2] in reach:
            leaves = flat(o[2], []); n = tw(o[2])
            if len(leaves) > 2 or True:
                leaves.sort(key=lambda x: tuple(hc(x, k) for k in range(n)))   # stable: equal terms keep their order
                acc = leaves[0]
                for j, x in enumerate(leaves[1:]):
                    rid = o[2] if j == len(leaves) - 2 else new(); out.append([(5 << 16) | 129, o[1], rid, acc, x]); acc = rid
                nsum += 1; continue
        if op == 148 and o[2] in reach:
            n = tw(o[3]); prods = []
            for j in range(n):
                ea, eb, m = new(), new(), new()
                out += [[(5 << 16) | 81, f32, ea, o[3], j], [(5 << 16) | 81, f32, eb, o[4], j], [(5 << 16) | 133, f32, m, ea, eb]]
                prods.append((H('mul', tuple(sorted((hc(o[3], j), hc(o[4], j))))), j, m))
            prods.sort(); acc = prods[0][2]
            for j, pr in enumerate(prods[1:]):
                rid = o[2] if j == len(prods) - 2 else new(); out.append([(5 << 16) | 129, f32, rid, acc, pr[2]]); acc = rid
            ndot += 1; continue
        out.append(o)
    hdr[3] = bound; ow = hdr + [q for o in out for q in o]
    open(dst, 'wb').write(struct.pack('<%dI' % len(ow), *ow))
    return 'root %%%d: %d sums and %d dot products rewritten; position hash %s' % (root, nsum, ndot, ' '.join('%04x' % (hc(root, k) & 0xffff) for k in range(tw(root))))
if __name__ == '__main__': print(canon(sys.argv[1], sys.argv[2]))
