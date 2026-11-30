#!/usr/bin/python3
# spvshow.py <in.spv> <out.spv> <id of the instruction to redirect> <float3 id>
# A diagnostic patch: the first operand of instruction <id> becomes a new float3 = (max(-x.r, 0), max(x.g, 0), |x.b| / 16) of the float3 <id>:
# red where its first component is NEGATIVE, green its (positive) second component, blue a dim copy of the size of the third.
import struct, sys
src, dst, target, x = sys.argv[1], sys.argv[2], int(sys.argv[3]), int(sys.argv[4])
b = open(src, 'rb').read(); w = list(struct.unpack('<%dI' % (len(b) // 4), b)); hdr, i, ins = w[:5], 5, []
while i < len(w):
    n = w[i] >> 16; ins.append(w[i:i + n]); i += n
bound = hdr[3]
def new():
    global bound; bound += 1; return bound - 1
def op(o): return o[0] & 0xffff
f32 = next(o[1] for o in ins if op(o) == 22 and o[2] == 32); v3f = next(o[1] for o in ins if op(o) == 23 and o[2] == f32 and o[3] == 3)
glsl = next(o[1] for o in ins if op(o) == 11)
zero = new(); k16 = new(); decl = [[(4 << 16) | 43, f32, zero, 0], [(4 << 16) | 43, f32, k16, 0x3d800000]]
fi = next(k for k, o in enumerate(ins) if op(o) == 54); ti = next(k for k, o in enumerate(ins) if len(o) > 2 and o[2] == target)
r, g, bl, nr, mr, mg, ab, sb, vec = (new() for _ in range(9))
body = [[(5 << 16) | 81, f32, r, x, 0], [(5 << 16) | 81, f32, g, x, 1], [(5 << 16) | 81, f32, bl, x, 2], [(4 << 16) | 127, f32, nr, r],
        [(7 << 16) | 12, f32, mr, glsl, 40, nr, zero], [(7 << 16) | 12, f32, mg, glsl, 40, g, zero], [(6 << 16) | 12, f32, ab, glsl, 4, bl], [(5 << 16) | 133, f32, sb, ab, k16],
        [(6 << 16) | 80, v3f, vec, mr, mg, sb]]
idx = 5 if op(ins[ti]) == 12 else 3
old = ins[ti][idx]; ins[ti] = ins[ti][:idx] + [vec] + ins[ti][idx + 1:]
ins = ins[:fi] + decl + ins[fi:ti] + body + ins[ti:]; hdr[3] = bound
o = hdr + [q for a in ins for q in a]; open(dst, 'wb').write(struct.pack('<%dI' % len(o), *o)); print('patched %%%d: operand %%%d -> %%%d' % (target, old, vec))
