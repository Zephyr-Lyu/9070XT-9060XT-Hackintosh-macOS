#include <metal_stdlib>
using namespace metal;
inline ushort n48_sgi() { return __metal_get_simdgroup_index_in_threadgroup(ushort()); }
inline ushort n48_lane() { return __metal_get_thread_index_in_simdgroup(ushort()); }
inline uint n48_sgsize() { return __metal_get_simdgroup_size(uint()); }
struct N48MMDesc { int m, n, k; bool tl, tr, relaxed; int mode; };
template <typename T> inline float n48f(T v) { return float(v); }
template <typename ACC, typename TA, typename TB, typename TC, typename PA, typename PB, typename PC>
inline void n48mm(thread const N48MMDesc &d, PA a, long a0, long a1, long as0, long as1, long ab,
                  PB b, long b0, long b1, long bs0, long bs1, long bb,
                  PC c, long c0, long c1, long cs0, long cs1, long cb, int threads, int single) {
    long M = min((long)d.m, c1), N = min((long)d.n, c0);
    M = min(M, d.tl ? a0 : a1); N = min(N, d.tr ? b1 : b0);
    long K = min(d.tl ? a1 : a0, d.tr ? b0 : b1); if (d.k >= 0) K = min(K, (long)d.k);
    long tid = 0, step = 1;
    if (!single) { long sg = max((long)n48_sgsize(), 1l); long groups = max((long)threads / sg, 1l); tid = (long)(n48_sgi() % groups) * sg + (long)n48_lane(); step = groups * sg; }
    for (long e = tid; e < M * N; e += step) {
        long m = e / N, n = e % N;
        ACC acc = 0;
        for (long k = 0; k < K; k++) {
            long ia = ab + (d.tl ? m * as0 + k * as1 : k * as0 + m * as1);
            long ib = bb + (d.tr ? k * bs0 + n * bs1 : n * bs0 + k * bs1);
            acc += ACC(a[ia]) * ACC(b[ib]);
        }
        long ic = cb + n * cs0 + m * cs1;
        if (d.mode == 1) acc += ACC(c[ic]);
        c[ic] = TC(acc);
    }
}
// Metal 268: convolution2d (NHWC activation [C, W, H, N], HWIO weights [O, I, KW, KH], destination [O, W, H, N]; dim 0 innermost).
// Source position = destination * stride + offset - ((kernel - 1) * dilation + 1) / 2 + tap * dilation (vector .x = width), as Apple's
// library computes it; taps outside the activation tensor read 0.
struct N48CVDesc { int4 dst; int4 src; int2 kern; int act, wl; int2 strides; int2 dil; int groups; bool relaxed; char pad0[3]; int mode; char pad1[4]; };
template <typename ACC, typename TA, typename TW, typename TD, typename PA, typename PW, typename PD>
inline void n48cv(thread const N48CVDesc &d, PA a, long a0, long a1, long a2, long a3, long as0, long as1, long as2, long as3, long ab,
                  PW w, long w0, long w1, long w2, long w3, long ws0, long ws1, long ws2, long ws3, long wb,
                  PD o, long o0, long o1, long o2, long o3, long os0, long os1, long os2, long os3, long ob, int threads, thread const int2 &off) {
    long O = min((long)d.dst.x, min(o0, w0)), OW = min((long)d.dst.y, o1), OH = min((long)d.dst.z, o2), NB = min((long)d.dst.w, min(o3, a3));
    long C = min((long)d.src.x, min(a0, w1)), KW = min((long)d.kern.x, w2), KH = min((long)d.kern.y, w3);
    long px = ((d.kern.x - 1) * d.dil.x + 1) / -2, py = ((d.kern.y - 1) * d.dil.y + 1) / -2;
    long sg = max((long)n48_sgsize(), 1l), groups = max((long)threads / sg, 1l);
    long tid = (long)(n48_sgi() % groups) * sg + (long)n48_lane(), step = groups * sg;
    for (long e = tid; e < O * OW * OH * NB; e += step) {
        long oc = e % O, r = e / O, x = r % OW; r /= OW; long y = r % OH, n = r / OH;
        ACC acc = 0;
        for (long ky = 0; ky < KH; ky++) {
            long sy = y * d.strides.y + off.y + py + ky * d.dil.y; if (sy < 0 || sy >= a2) continue;
            for (long kx = 0; kx < KW; kx++) {
                long sx = x * d.strides.x + off.x + px + kx * d.dil.x; if (sx < 0 || sx >= a1) continue;
                for (long c = 0; c < C; c++)
                    acc += ACC(a[ab + c * as0 + sx * as1 + sy * as2 + n * as3]) * ACC(w[wb + oc * ws0 + c * ws1 + kx * ws2 + ky * ws3]);
            }
        }
        long io = ob + oc * os0 + x * os1 + y * os2 + n * os3;
        if (d.mode == 1) acc += ACC(o[io]);
        o[io] = TD(acc);
    }
}
