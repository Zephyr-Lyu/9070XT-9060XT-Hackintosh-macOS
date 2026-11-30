#!/usr/bin/python3
# getbc.py <libraries.data> <function name> <out.bc>: cuts one function's bitcode (wrapper form) out of Metal's own library cache
# ($(getconf DARWIN_USER_CACHE_DIR)<bundle id>/com.apple.metal/<n>/libraries.data), found by the function's name.
import sys, struct
b = open(sys.argv[1], 'rb').read(); name = sys.argv[2].encode(); i = -1
while True:
    i = b.find(name + b'\0', i + 1)
    if i < 0: sys.exit('not found')
    j = b.find(b'\xde\xc0\x17\x0b', i, i + len(name) + 400)
    if j < 0: continue
    magic, ver, off, size, cpu = struct.unpack('<IIIII', b[j:j + 20])
    open(sys.argv[3], 'wb').write(b[j:j + off + size]); print('wrote %d bytes (bitcode %d) from offset %d' % (off + size, size, j)); break
