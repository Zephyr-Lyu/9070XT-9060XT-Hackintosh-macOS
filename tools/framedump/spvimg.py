#!/usr/bin/python3
# spvimg.py <file.spv>...: the image types of a SPIR-V module (dimension, sampled / storage, format) and the capabilities it declares
import struct, sys
DIM = {0: '1D', 1: '2D', 2: '3D', 3: 'Cube', 5: 'Buffer', 6: 'SubpassData'}
FMT = {0: 'Unknown', 1: 'Rgba32f', 2: 'Rgba16f', 3: 'R32f', 4: 'Rgba8', 5: 'Rgba8Snorm', 6: 'Rg32f', 7: 'Rg16f', 8: 'R11fG11fB10f', 9: 'R16f', 10: 'Rgba16', 11: 'Rgb10A2', 12: 'Rg16', 13: 'Rg8', 14: 'R16', 15: 'R8', 21: 'Rgba32i', 24: 'R32i', 30: 'Rgba32ui', 33: 'R32ui'}
CAP = {55: 'StorageImageReadWithoutFormat', 56: 'StorageImageWriteWithoutFormat', 49: 'StorageImageExtendedFormats'}
for f in sys.argv[1:]:
    w = struct.unpack('<%dI' % (len(open(f, 'rb').read()) // 4), open(f, 'rb').read()); i = 5; out = []; caps = []
    while i < len(w):
        op, n = w[i] & 0xffff, w[i] >> 16
        if n == 0: break
        if op == 25: out.append('%s %s fmt=%s' % (DIM.get(w[i + 3], w[i + 3]), {1: 'sampled', 2: 'STORAGE', 0: 'runtime'}[w[i + 7]], FMT.get(w[i + 8], w[i + 8])))
        if op == 17 and w[i + 1] in CAP: caps.append(CAP[w[i + 1]])
        i += n
    print(f.split('/')[-1][:16], '|', '; '.join(out), '| caps:', ', '.join(caps) or '-')
