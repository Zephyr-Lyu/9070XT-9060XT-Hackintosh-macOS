#!/usr/bin/python3
# mkmetallib.py <bitcode .bc (wrapper form)> <entry name> <type: vertex|fragment|kernel> <out.metallib> [libraries.data to take VERS from]
# Wraps ONE function's bitcode module into a one-function metallib (layout learned from a library Metal itself wrote).
import sys, struct, hashlib
bc = open(sys.argv[1], 'rb').read(); name = sys.argv[2].encode(); ty = {'vertex': 0, 'fragment': 1, 'kernel': 2}[sys.argv[3]]; out = sys.argv[4]
vers = bytes.fromhex('0100080001000100')
if len(sys.argv) > 5:
    b = open(sys.argv[5], 'rb').read(); i = b.find(b'NAME' + struct.pack('<H', len(name) + 1) + name + b'\0')
    if i >= 0:
        j = b.find(b'VERS\x08\x00', i, i + 400)
        if j >= 0: vers = b[j + 6:j + 14]
        k = b.find(b'TYPE\x01\x00', i, i + 400)
        if k >= 0 and b[k + 6] != ty: print('note: the library says type', b[k + 6], 'for this entry, building type', ty)
def tag(t, d): return t + struct.pack('<H', len(d)) + d
entry = tag(b'NAME', name + b'\0') + tag(b'TYPE', bytes([ty])) + tag(b'HASH', hashlib.sha256(bc).digest()) + tag(b'OFFT', struct.pack('<QQQ', 0, 0, 0)) + tag(b'VERS', vers) + tag(b'MDSZ', struct.pack('<Q', len(bc)))
flist = struct.pack('<I', 1) + struct.pack('<I', len(entry) + 4 + 4) + entry          # count, entry size (the size field + tags + ENDT)
md = struct.pack('<I', 8) + b'ENDT'
fl_off = 88; fl_size = len(flist); pub_off = fl_off + fl_size + 4; prv_off = pub_off + 8; bc_off = prv_off + 8; total = bc_off + len(bc)
hdr = b'MTLB' + struct.pack('<HHHH', 0x8001, 2, 2, 0) + struct.pack('<I', 0) + struct.pack('<QQQQQQQQQ', total, fl_off, fl_size, pub_off, 8, prv_off, 8, bc_off, len(bc))
data = hdr + flist + b'ENDT' + md + md + bc
assert len(hdr) == 88 and len(data) == total, (len(hdr), len(data), total)
open(out, 'wb').write(data); print('wrote', out, total, 'bytes; type', ty, 'vers', vers.hex())
