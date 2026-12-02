#!/usr/bin/env python3
# VP9 IVF helpers for the VP9 test streams (vp9_media.sh); files in, files out, nothing else.
#   vp9_ivf.py concat out.ivf a.ivf b.ivf ...   frames of every input one after the other (a size switch at each input's key frame)
#   vp9_ivf.py split out.ivf in.ivf             every frame of a superframe as its own IVF frame (samples of hidden frames only)
#   vp9_ivf.py inject out.ivf in.ivf N          after every N-th sample one show_existing_frame of reference 0 (shows LAST again)
#   vp9_ivf.py to10 out.ivf in.ivf               profile 0 -> profile 2 (10-bit) headers, see To10
#   vp9_ivf.py check10 ffmpeg x10.ivf src8.ivf  the 10-bit stream decodes (FFmpeg's vp9) to its 8-bit source's pictures x4 (no
#                                               desync: a CATEGORY6 token would garble every picture after it)
#   vp9_ivf.py info in.ivf                      samples, frames, superframes, hidden frames, show_existing frames, sizes
# Every output frame gets the next timestamp (0, 1, 2, ...), so FFmpeg's framemd5 lists every shown picture.
import struct, sys


def read(path):
    d = open(path, 'rb').read()
    assert d[:4] == b'DKIF', path
    hl = struct.unpack_from('<H', d, 6)[0]
    hdr = bytearray(d[:hl])
    out, at = [], hl
    while at + 12 <= len(d):
        n = struct.unpack_from('<I', d, at)[0]
        out.append(d[at + 12:at + 12 + n])
        at += 12 + n
    return hdr, out


def write(path, hdr, frames):
    hdr = bytearray(hdr)
    struct.pack_into('<I', hdr, 24, len(frames))
    with open(path, 'wb') as f:
        f.write(hdr)
        for i, fr in enumerate(frames):
            f.write(struct.pack('<IQ', len(fr), i))
            f.write(fr)


def split(data):
    m = data[-1]
    if m & 0xe0 == 0xc0:
        n, mag = (m & 7) + 1, ((m >> 3) & 3) + 1
        idx = 2 + mag * n
        if len(data) >= idx and data[-idx] == m:
            p, at, out = len(data) - idx + 1, 0, []
            for i in range(n):
                s = int.from_bytes(data[p + i * mag:p + (i + 1) * mag], 'little')
                if s:
                    out.append(data[at:at + s])
                at += s
            return out
    return [data]


def bits(fr):
    v = int.from_bytes(fr[:8].ljust(8, b'\0'), 'big')
    return lambda pos, n: (v >> (64 - pos - n)) & ((1 << n) - 1)


def describe(fr):
    b = bits(fr)
    profile = b(2, 1) | b(3, 1) << 1
    pos = 4 + (profile == 3)
    if b(pos, 1):
        return 'existing', profile
    show = b(pos + 2, 1)
    return ('key' if not b(pos + 1, 1) else 'inter') + ('' if show else '-hidden'), profile


class BR:
    def __init__(self, d):
        self.d, self.pos = d, 0

    def f(self, n):
        v = 0
        for _ in range(n):
            if self.pos >= len(self.d) * 8:
                raise ValueError('header past the frame')
            v = v << 1 | (self.d[self.pos >> 3] >> (7 - (self.pos & 7))) & 1
            self.pos += 1
        return v


class To10:
    """Profile 0 (8-bit) VP9 -> profile 2 (10-bit): the same coded frames with a profile 2 uncompressed header (profile bits,
    ten_or_twelve_bit = 0 in key frames, colour config in intra-only frames). Decoders then reconstruct at 10 bits (10-bit
    quantizer tables, 10-bit prediction), which is a valid profile 2 stream as long as no coefficient uses the CATEGORY6 token
    (its extra bits depend on the bit depth): encode the source at a high quantizer. The build of FFmpeg here has no 10-bit
    libvpx encoder, hence this."""

    def __init__(self):
        self.ref_w, self.ref_h = [0] * 8, [0] * 8

    def frame(self, fr):
        r = BR(fr)
        assert r.f(2) == 2
        low, high = r.f(1), r.f(1)
        assert (low, high) == (0, 0), 'profile 0 source only'
        out = [(2, 2), (0, 1), (1, 1)]          # marker, profile low 0, high 1 = profile 2
        def copy(n):
            v = r.f(n)
            out.append((v, n))
            return v
        if copy(1):                              # show_existing_frame
            copy(3)
            return self.pack(out, r, fr, True)
        ftype, show, err = copy(1), copy(1), copy(1)
        intra_only = refresh = 0
        if ftype == 0:
            assert copy(24) == 0x498342
            out.append((0, 1))                   # ten_or_twelve_bit = 0: 10-bit
            cs = copy(3)
            assert cs != 7
            copy(1)                              # colour range
            w, h = copy(16) + 1, copy(16) + 1
            if copy(1): copy(32)
            refresh = 0xff
        else:
            if not show: intra_only = copy(1)
            if not err: copy(2)
            if intra_only:
                assert copy(24) == 0x498342
                out += [(0, 1), (1, 3), (0, 1)]  # profile > 0 intra-only: colour config (10-bit, BT.601, studio range)
                refresh = copy(8)
                w, h = copy(16) + 1, copy(16) + 1
                if copy(1): copy(32)
            else:
                refresh = copy(8)
                idx = []
                for _ in range(3):
                    idx.append(copy(3)); copy(1)
                found = None
                for i in range(3):
                    if copy(1):
                        found = idx[i]
                        break
                if found is None: w, h = copy(16) + 1, copy(16) + 1
                else: w, h = self.ref_w[found], self.ref_h[found]
                if copy(1): copy(32)
                copy(1)                          # allow_high_precision_mv
                if not copy(1): copy(2)          # interp filter
        if not err: copy(1); copy(1)
        copy(2)
        copy(6); copy(3)                         # loop filter level, sharpness
        if copy(1) and copy(1):
            for _ in range(6):
                if copy(1): copy(7)
        copy(8)
        for _ in range(3):
            if copy(1): copy(5)
        if copy(1):                              # segmentation
            if copy(1):
                for _ in range(7):
                    if copy(1): copy(8)
                if copy(1):
                    for _ in range(3):
                        if copy(1): copy(8)
            if copy(1):
                copy(1)
                for _ in range(8):
                    for j, b in enumerate((8, 6, 2, 0)):
                        if copy(1):
                            copy(b)
                            if j < 2: copy(1)
        sb = (((w + 7) >> 3) + 7) >> 3
        mn, mx = 0, 1
        while (64 << mn) < sb: mn += 1
        while (sb >> mx) >= 4: mx += 1
        mx -= 1
        c = mn
        while c < mx and copy(1): c += 1
        if copy(1): copy(1)
        copy(16)                                 # header_size_in_bytes
        for i in range(8):
            if refresh >> i & 1: self.ref_w[i], self.ref_h[i] = w, h
        return self.pack(out, r, fr, False)

    @staticmethod
    def pack(out, r, fr, existing):
        bits = ''.join(format(v, '0%db' % n) for v, n in out)
        bits += '0' * (-len(bits) % 8)
        head = int(bits, 2).to_bytes(len(bits) // 8, 'big')
        return head + (b'' if existing else fr[(r.pos + 7) // 8:])


def superframe(parts):
    if len(parts) == 1:
        return parts[0]
    mag = max(1, (max(len(p) for p in parts).bit_length() + 7) // 8) - 1
    marker = 0xc0 | mag << 3 | (len(parts) - 1)
    idx = bytes([marker]) + b''.join(len(p).to_bytes(mag + 1, 'little') for p in parts) + bytes([marker])
    return b''.join(parts) + idx


def main():
    cmd = sys.argv[1]
    if cmd == 'check10':
        import array, subprocess
        ff, x10, src = sys.argv[2:5]
        dec = lambda p, fmt: subprocess.run([ff, '-v', 'error', '-c:v', 'vp9', '-i', p, '-f', 'rawvideo', '-pix_fmt', fmt, '-'],
                                            check=True, capture_output=True).stdout
        a, b = dec(src, 'yuv420p'), array.array('H', dec(x10, 'yuv420p10le'))
        w, h = struct.unpack_from('<HH', read(src)[0], 12)
        fs = w * h * 3 // 2
        worst = 0.0 if len(b) == len(a) else 99.0
        for i in range(min(len(a), len(b)) // fs):
            n = s = 0
            for k in range(i * fs, (i + 1) * fs, 13):
                s += abs(a[k] - (b[k] >> 2)); n += 1
            worst = max(worst, s / n)
        ok = len(b) == len(a) and len(a) and worst < 4
        print('%s 10-bit %s: %d pictures, worst mean |8-bit - 10-bit/4| %.2f' % ('PASS' if ok else 'FAIL', x10, len(a) // fs, worst))
        sys.exit(0 if ok else 1)
    if cmd == 'to10':
        hdr, frames = read(sys.argv[3])
        t = To10()
        write(sys.argv[2], hdr, [superframe([t.frame(x) for x in split(f)]) for f in frames])
        return
    if cmd == 'concat':
        hdr, frames = None, []
        for p in sys.argv[3:]:
            h, f = read(p)
            hdr = hdr or h
            frames += f
        write(sys.argv[2], hdr, frames)
    elif cmd == 'split':
        hdr, frames = read(sys.argv[3])
        write(sys.argv[2], hdr, [x for f in frames for x in split(f)])
    elif cmd == 'inject':
        hdr, frames = read(sys.argv[3])
        every, out = int(sys.argv[4]), []
        profile = describe(split(frames[0])[0])[1]
        sx = bytes([0x80 | (profile & 1) << 5 | (profile >> 1) << 4 | 0x08 | 0])
        for i, f in enumerate(frames):
            out.append(f)
            if i % every == every - 1:
                out.append(sx)
        write(sys.argv[2], hdr, out)
    elif cmd == 'info':
        hdr, frames = read(sys.argv[2])
        kinds = {}
        sup = 0
        for f in frames:
            parts = split(f)
            sup += len(parts) > 1
            for x in parts:
                k = describe(x)[0]
                kinds[k] = kinds.get(k, 0) + 1
        w, h = struct.unpack_from('<HH', hdr, 12)
        print('%s: %dx%d, %d samples, %d superframes, %s' % (sys.argv[2], w, h, len(frames), sup,
              ', '.join('%s %d' % kv for kv in sorted(kinds.items()))))
    else:
        sys.exit('usage: vp9_ivf.py concat|split|inject|info ...')


main()
