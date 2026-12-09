#!/usr/bin/python3
# spvmark.py <in.spv> <out.spv> <output variable id> <id:r,g,b> ...
# Diagnostic: every original store to the output variable is removed; right after each instruction whose result is <id> the output variable
# is written with the colour r,g,b (alpha 1). The colour a pixel ends with tells the last marked point its invocation passed.
# The pseudo id "start" marks the first block of the function (written before its first branch).
import struct, sys
src, dst, outv, marks = sys.argv[1], sys.argv[2], int(sys.argv[3]), sys.argv[4:]
b = open(src, 'rb').read(); w = list(struct.unpack('<%dI' % (len(b) // 4), b)); hdr, i, ins = w[:5], 5, []
while i < len(w):
    n = w[i] >> 16; ins.append(w[i:i + n]); i += n
bound = hdr[3]
def new():
    global bound; bound += 1; return bound - 1
def op(o): return o[0] & 0xffff
def fbits(x): return struct.unpack('<I', struct.pack('<f', x))[0]
f32 = next(o[1] for o in ins if op(o) == 22 and o[2] == 32); v4f = next(o[1] for o in ins if op(o) == 23 and o[2] == f32 and o[3] == 4)
fi = next(k for k, o in enumerate(ins) if op(o) == 54); decl = []; at = {}
for m in marks:
    key, col = m.split(':'); comp = [float(x) for x in col.split(',')] + [1.0]; cs = []
    for c in comp: cid = new(); decl.append([(4 << 16) | 43, f32, cid, fbits(c)]); cs.append(cid)
    vec = new(); decl.append([(7 << 16) | 44, v4f, vec] + cs); at[key] = vec
out = []; started = False
for k, o in enumerate(ins):
    if op(o) == 62 and o[1] == outv: continue
    if k >= fi and not started and 'start' in at and op(o) in (249, 250, 247, 246):   # the first branch / merge of the function: mark before it
        out.append([(3 << 16) | 62, outv, at['start']]); started = True
    out.append(o)
    if len(o) > 2 and str(o[2]) in at and op(o) not in (248, 62, 249, 250): out.append([(3 << 16) | 62, outv, at[str(o[2])]])
ins = out[:fi] + decl + out[fi:]; hdr[3] = bound
o = hdr + [q for a in ins for q in a]; open(dst, 'wb').write(struct.pack('<%dI' % len(o), *o)); print('marks:', ' '.join(marks))
