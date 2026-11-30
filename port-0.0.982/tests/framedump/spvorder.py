#!/usr/bin/python3
# spvorder.py <a.spv> <b.spv> ...: an ORDER-SENSITIVE hash of the value stored to the Position built-in (a float addition is its left operand
# then its right one, a dot product its components in order; shuffles / inserts / extracts are still looked through, a multiplication's two
# operands are unordered because that is exact). Equal hashes = the modules execute the same additions in the same order.
import struct, sys, hashlib
def H(*a): return int.from_bytes(hashlib.sha256(repr(a).encode()).digest()[:8], 'little')
def analyse(p):
    b = open(p, 'rb').read(); w = struct.unpack('<%dI' % (len(b) // 4), b); i = 5; ins = []
    while i < len(w):
        n = w[i] >> 16; ins.append(w[i:i + n]); i += n
    d = {}; deco = {}; store = {}; pos = None
    for o in ins:
        op = o[0] & 0xffff
        if op == 71: deco.setdefault(o[1], []).append(tuple(o[2:]))
        if op == 71 and o[2] == 11 and o[3] == 0: pos = o[1]
        if 19 <= op <= 33: d[o[1]] = o
        elif op in (1, 41, 42, 43, 44, 46, 55, 57, 59, 61, 65, 66, 79, 80, 81, 82, 83, 12, 245) or (len(o) > 2 and 86 <= op <= 215): d[o[2]] = o
        if op == 62: store[o[1]] = o[2]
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
        elif op in (28, 29, 30, 33): r = H('ty', op, tuple(hs(x) for x in o[2:]))
        elif 19 <= op <= 33: r = H('ty', op, tuple(o[2:]))
        elif op == 59: r = H('var', o[3], tuple(sorted(deco.get(i, []))))
        elif op in (65, 66): r = H('ac', hs(o[3]), tuple(hc(x, 0) for x in o[4:]))
        else: r = H('v', tuple(hc(i, k) for k in range(tw(i))))
        sm[i] = r; return r
    def hc(i, k):
        key = (i, k)
        if key in cm: return cm[key]
        if key in busy: return H('cycle')
        o = d.get(i)
        if o is None: return H('?')
        busy.add(key); op = o[0] & 0xffff; K = lambda x: k if tw(x) > 1 else 0
        if op == 43: r = H('zero') if not any(o[3:]) else H('c', hs(o[1]), tuple(o[3:]))
        elif op == 44: r = hc(o[3 + k], 0)
        elif op == 46: r = H('zero')
        elif op == 1: r = H('undef')
        elif op == 61: r = H('load', hs(o[3]), k)
        elif op == 83: r = hc(o[3], k)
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
        elif op == 129: r = H('add', hc(o[3], K(o[3])), hc(o[4], K(o[4])))                     # ORDERED
        elif op == 133: r = H('mul', tuple(sorted((hc(o[3], K(o[3])), hc(o[4], K(o[4]))))))
        elif op == 142: r = H('mul', tuple(sorted((hc(o[3], k), hc(o[4], 0)))))
        elif op == 148: r = H('dot', tuple(H('mul', tuple(sorted((hc(o[3], j), hc(o[4], j))))) for j in range(tw(o[3]))))   # ORDERED
        elif op == 12: r = H('ext', o[4], tuple(hc(x, K(x)) for x in o[5:]))
        elif op == 245:
            hv = sorted(set(hc(o[j], k) for j in range(3, len(o), 2))); r = hv[0] if len(hv) == 1 else H('phi', tuple(hv))
        elif op == 169: r = H('sel', hc(o[3], K(o[3])), hc(o[4], k), hc(o[5], k))
        else:
            ch = [hc(x, K(x)) for x in o[3:]]; r = H('op', op, tuple(sorted(ch)) if op in (128, 132, 197, 198, 199, 164, 165, 166, 167, 170, 171, 180, 182) else tuple(ch))
        busy.discard(key); cm[key] = r; return r
    root = store.get(pos)
    def res(i):
        o = d.get(i)
        if o and (o[0] & 0xffff) == 81 and len(o) == 5 and tw(o[3]) == 1:
            c = d.get(o[3]); idx = o[4]
            while c and (c[0] & 0xffff) == 82:
                if len(c) == 6 and c[5] == idx: return res(c[3])
                c = d.get(c[4])
        return i
    root = res(root); return ' '.join('%016x' % hc(root, k) for k in range(tw(root)))
for p in sys.argv[1:]: print(p.split('vs-')[-1][:8], p.rsplit('.', 2)[-2], analyse(p))
