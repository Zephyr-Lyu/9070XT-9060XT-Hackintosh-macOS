#!/usr/bin/python3
# spvbias.py <in.spv> <out.spv> <id of a Dref sample> <output variable id> <b1> <b2> <b3>
# A diagnostic patch of a fragment shader's shadow test: right after the depth-compare sample <id>, the output variable is written with
# (compare at dref - b1, compare at dref - b2, compare at dref - b3, 1), and every later store to that variable is removed. Shows how much
# bias makes a shadow go away (acne: a small one; a real occluder: none).
import struct, sys
src, dst, sid, outv = sys.argv[1], sys.argv[2], int(sys.argv[3]), int(sys.argv[4]); bias = [float(x) for x in sys.argv[5:8]]
b = open(src, 'rb').read(); w = list(struct.unpack('<%dI' % (len(b) // 4), b)); hdr, i, ins = w[:5], 5, []
while i < len(w):
    n = w[i] >> 16; ins.append(w[i:i + n]); i += n
bound = hdr[3]
def new():
    global bound; bound += 1; return bound - 1
def op(o): return o[0] & 0xffff
f32 = next(o[1] for o in ins if op(o) == 22 and o[2] == 32); v4f = next(o[1] for o in ins if op(o) == 23 and o[2] == f32 and o[3] == 4)
si = next(k for k, o in enumerate(ins) if op(o) in (89, 90) and o[2] == sid); s = ins[si]; simg, coord, dref, rest = s[3], s[4], s[5], s[6:]
fi = next(k for k, o in enumerate(ins) if op(o) == 54)
one = new(); decl = [[(4 << 16) | 43, f32, one, 0x3f800000]]; body = []; res = []
for bv in bias:
    c = new(); decl.append([(4 << 16) | 43, f32, c, struct.unpack('<I', struct.pack('<f', bv))[0]])
    d2, r = new(), new(); body += [[(5 << 16) | 131, f32, d2, dref, c], [((6 + len(rest)) << 16) | op(s), f32, r, simg, coord, d2] + rest]; res.append(r)
vec = new(); body += [[(7 << 16) | 80, v4f, vec] + res + [one], [(3 << 16) | 62, outv, vec]]
tail = [o for o in ins[si + 1:] if not (op(o) == 62 and o[1] == outv)]
ins = ins[:fi] + decl + ins[fi:si + 1] + body + tail; hdr[3] = bound
o = hdr + [q for a in ins for q in a]; open(dst, 'wb').write(struct.pack('<%dI' % len(o), *o)); print('patched after sample %%%d: output %%%d <- compare at dref - %s' % (sid, outv, bias))
