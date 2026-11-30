#!/usr/bin/python3
# spvnan.py <in.spv> <out.spv> <id of the instruction to redirect> <id r> <id g> <id b>
# A diagnostic patch of a fragment shader: the first operand of instruction <id> (a VectorShuffle / use of a float3) is replaced by a new
# float3 whose components are 1.0 where the float3 values <id r>, <id g>, <id b> hold a NaN or an infinity in any component, else 0.0.
import struct, sys
src, dst = sys.argv[1], sys.argv[2]; target, ids = int(sys.argv[3]), [int(x) for x in sys.argv[4:7]]
b = open(src, 'rb').read(); w = list(struct.unpack('<%dI' % (len(b) // 4), b)); hdr, i, ins = w[:5], 5, []
while i < len(w):
    n = w[i] >> 16; ins.append(w[i:i + n]); i += n
bound = hdr[3]
def new():
    global bound; bound += 1; return bound - 1
def op(o): return o[0] & 0xffff
f32 = next(o[1] for o in ins if op(o) == 22 and o[2] == 32)
v3f = next(o[1] for o in ins if op(o) == 23 and o[2] == f32 and o[3] == 3)
tb = next((o[1] for o in ins if op(o) == 20), None)
decl = []
if tb is None: tb = new(); decl.append([(2 << 16) | 20, tb])
v3b = next((o[1] for o in ins if op(o) == 23 and o[2] == tb and o[3] == 3), None)
if v3b is None: v3b = new(); decl.append([(4 << 16) | 23, v3b, tb, 3])
one = new(); decl.append([(4 << 16) | 43, f32, one, 0x3f800000]); zero = new(); decl.append([(4 << 16) | 43, f32, zero, 0])
fi = next(k for k, o in enumerate(ins) if op(o) == 54)          # first OpFunction: declarations go before it
ti = next(k for k, o in enumerate(ins) if len(o) > 2 and o[2] == target and op(o) in (79, 81, 80, 82, 129, 133))
body = []; sel = []
for x in ids:
    a, c, d, e, s = new(), new(), new(), new(), new()
    body += [[(4 << 16) | 156, v3b, a, x], [(4 << 16) | 157, v3b, c, x], [(5 << 16) | 166, v3b, d, a, c], [(4 << 16) | 154, tb, e, d], [(6 << 16) | 169, f32, s, e, one, zero]]
    sel.append(s)
vec = new(); body.append([(6 << 16) | 80, v3f, vec] + sel)
old = ins[ti][3]; ins[ti] = ins[ti][:3] + [vec] + ins[ti][4:]
ins = ins[:fi] + decl + ins[fi:ti] + body + ins[ti:]
hdr[3] = bound
out = hdr + [x for o in ins for x in o]
open(dst, 'wb').write(struct.pack('<%dI' % len(out), *out)); print('patched: instruction %%%d now uses %%%d in place of %%%d; bound %d' % (target, vec, old, bound))
