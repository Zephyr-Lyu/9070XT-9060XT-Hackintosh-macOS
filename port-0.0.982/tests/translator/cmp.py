#!/usr/bin/python3
# cmp.py <a.bin> <b.bin>: do two runs of the light-culling kernel list the same lights? A word is idx0 | idx1<<10 | idx2<<20 | count<<30;
# only `count` indices are valid, and the ORDER of a tile's lights depends on the atomics, so the comparison is: the count of every word
# (deterministic: a tile's m lights fill words 3 at a time) and the multiset of valid indices in every run of consecutive counted words.
import sys, struct, collections
def load(p):
    d = open(p, 'rb').read(); return struct.unpack('<%dI' % (len(d) // 4), d)
A, B = load(sys.argv[1]), load(sys.argv[2])
def counts(w): return [x >> 30 for x in w]
def valid(x): return [(x >> (10 * k)) & 1023 for k in range(x >> 30)]
ca, cb = counts(A), counts(B)
same_counts = ca == cb
def runs(w):   # maximal runs of words with count > 0 -> multiset of their valid indices
    out = []; cur = None
    for i, x in enumerate(w):
        if x >> 30:
            if cur is None: cur = [i, collections.Counter()]
            cur[1].update(valid(x))
        elif cur is not None: out.append((cur[0], tuple(sorted(cur[1].items())))); cur = None
    if cur is not None: out.append((cur[0], tuple(sorted(cur[1].items()))))
    return out
ra, rb = runs(A), runs(B)
ha = collections.Counter(i for x in A for i in valid(x)); hb = collections.Counter(i for x in B for i in valid(x))
print('words %d; counted words %d / %d; valid indices %d / %d; distinct lights %d / %d' % (len(A), sum(1 for c in ca if c), sum(1 for c in cb if c), sum(ha.values()), sum(hb.values()), len(ha), len(hb)))
print('per-word counts identical: %s; per-tile light sets identical: %s (%d runs); global histogram identical: %s' % (same_counts, ra == rb, len(ra), ha == hb))
if not same_counts:
    d = [i for i in range(len(ca)) if ca[i] != cb[i]][:6]; print('  first differing counts at', [(i, ca[i], cb[i]) for i in d])
sys.exit(0 if (same_counts and ra == rb) else 1)
