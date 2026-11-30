import sys, os, struct
d = sys.argv[1]; n = 0; flat = []
for f in sorted(os.listdir(d)):
    if not f.endswith('.spv'): continue
    b = open(os.path.join(d, f), 'rb').read(); n += 1
    w = struct.unpack('<%dI' % (len(b) // 4), b[:len(b) // 4 * 4]); i = 5; loops = 0; sw = 0
    while i < len(w):
        wc = w[i] >> 16; op = w[i] & 0xffff
        if wc == 0: break
        if op == 246: loops += 1
        elif op == 251: sw = max(sw, (wc - 3) // 2)
        i += wc
    if loops <= 1 and sw >= 8: flat.append((f[:-4], len(b), loops, sw))
print('spv files', n, 'flattened', len(flat))
for x in flat: print(' ', x[0], x[1], 'bytes loops', x[2], 'switch targets', x[3])
