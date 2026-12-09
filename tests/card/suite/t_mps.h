// MPSGraph layers (Metal 209): MPS NDArray kernels use dynamic threadgroup memory and link prefix/postfix hooks as linkedFunctions;
// on 208 their threadgroup specialisation was refused and softmax / reductions / strided convolutions wrote zeros (Geekbench 7 ML workloads).
#import <MetalPerformanceShadersGraph/MetalPerformanceShadersGraph.h>
#include <math.h>
static float mps_rnd(uint32_t *s) { *s = *s * 1664525u + 1013904223u; return ((*s >> 8) & 0xffff) / 32768.0f - 1.0f; }
typedef MPSGraphTensor *(^MPSBody)(MPSGraph *g, MPSGraphTensor *x, MPSGraphTensor *w);
// runs body on x (+ optional w) in f32 or f16 (cast inside the graph); returns the max abs error vs ref relative to max |ref|
static double MPSRUN(BOOL half, NSArray<NSNumber *> *xs, const float *x, NSArray<NSNumber *> *ws, const float *w, const float *ref, size_t n, MPSBody body) {
    MPSGraphDevice *gd = [MPSGraphDevice deviceWithMTLDevice:D]; MPSGraph *g = [MPSGraph new];
    size_t nx = 1; for (NSNumber *v in xs) nx *= v.unsignedLongValue; size_t nw = 1; for (NSNumber *v in ws) nw *= v.unsignedLongValue;
    MPSGraphTensor *px = [g placeholderWithShape:xs dataType:MPSDataTypeFloat32 name:nil], *pw = ws ? [g placeholderWithShape:ws dataType:MPSDataTypeFloat32 name:nil] : nil;
    MPSGraphTensor *cx = half ? [g castTensor:px toType:MPSDataTypeFloat16 name:@"a"] : px, *cw = pw ? (half ? [g castTensor:pw toType:MPSDataTypeFloat16 name:@"b"] : pw) : nil;
    MPSGraphTensor *r = body(g, cx, cw); if (half) r = [g castTensor:r toType:MPSDataTypeFloat32 name:@"c"];
    NSMutableDictionary *f = [NSMutableDictionary dictionary];
    f[px] = [[MPSGraphTensorData alloc] initWithDevice:gd data:[NSData dataWithBytes:x length:nx * 4] shape:xs dataType:MPSDataTypeFloat32];
    if (pw) f[pw] = [[MPSGraphTensorData alloc] initWithDevice:gd data:[NSData dataWithBytes:w length:nw * 4] shape:ws dataType:MPSDataTypeFloat32];
    MPSGraphTensorData *td = [g runWithMTLCommandQueue:Q feeds:f targetTensors:@[ r ] targetOperations:nil][r];
    size_t no = 1; for (NSNumber *v in td.shape) no *= v.unsignedLongValue; if (!td || no != n) return INFINITY;
    float *o = calloc(n, 4); [[td mpsndarray] readBytes:o strideBytes:nil];
    double mr = 1e-9, me = 0; for (size_t i = 0; i < n; i++) { mr = fmax(mr, fabs(ref[i])); double e = fabs((double)o[i] - ref[i]); me = isnan(e) ? INFINITY : fmax(me, e); }
    free(o); return me / mr;
}
static void t_mpsgraph_layers(const char *T) {
    const int H = 33, W = 29, C = 21; uint32_t s = 7; size_t n = (size_t)H * W * C;
    float *x = malloc(n * 4); for (size_t i = 0; i < n; i++) x[i] = mps_rnd(&s) * 3;
    float *sm = malloc(n * 4), *mean = calloc(C, 4);
    for (size_t p = 0; p < (size_t)H * W; p++) { double m = -1e30, z = 0; for (int c = 0; c < C; c++) m = fmax(m, x[p * C + c]); for (int c = 0; c < C; c++) z += exp(x[p * C + c] - m); for (int c = 0; c < C; c++) sm[p * C + c] = exp(x[p * C + c] - m) / z; }
    for (int c = 0; c < C; c++) { double a = 0; for (size_t p = 0; p < (size_t)H * W; p++) a += x[p * C + c]; mean[c] = a / (H * W); }
    const int ci = 3, co = 16, OH = (H + 2 - 3) / 2 + 1, OW = (W + 2 - 3) / 2 + 1; float *cx = malloc((size_t)H * W * ci * 4), *cw = malloc(9 * ci * co * 4), *cr = calloc((size_t)OH * OW * co, 4);
    for (size_t i = 0; i < (size_t)H * W * ci; i++) cx[i] = mps_rnd(&s); for (int i = 0; i < 9 * ci * co; i++) cw[i] = mps_rnd(&s) * 0.3f;
    for (int oy = 0; oy < OH; oy++) for (int ox = 0; ox < OW; ox++) for (int o = 0; o < co; o++) { double a = 0;
        for (int ky = 0; ky < 3; ky++) for (int kx = 0; kx < 3; kx++) { int iy = oy * 2 - 1 + ky, ix = ox * 2 - 1 + kx; if (iy < 0 || ix < 0 || iy >= H || ix >= W) continue;
            for (int i = 0; i < ci; i++) a += cx[((size_t)iy * W + ix) * ci + i] * cw[((ky * 3 + kx) * ci + i) * co + o]; }
        cr[((size_t)oy * OW + ox) * co + o] = a; }
    char bad[400] = ""; int nb = 0;
    for (int h = 0; h < 2; h++) {
        const double tol = h ? 2e-2 : 1e-4; double e;
        e = MPSRUN(h, @[ @1, @(H), @(W), @(C) ], x, nil, NULL, sm, n, ^MPSGraphTensor *(MPSGraph *g, MPSGraphTensor *a, MPSGraphTensor *b) { (void)b; return [g softMaxWithTensor:a axis:3 name:nil]; });
        if (!(e <= tol)) nb += snprintf(bad + nb, sizeof bad - nb, " softmax %s err %.3g;", h ? "f16" : "f32", e);
        e = MPSRUN(h, @[ @1, @(H), @(W), @(C) ], x, nil, NULL, mean, C, ^MPSGraphTensor *(MPSGraph *g, MPSGraphTensor *a, MPSGraphTensor *b) { (void)b; return [g meanOfTensor:a axes:@[ @1, @2 ] name:nil]; });
        if (!(e <= tol)) nb += snprintf(bad + nb, sizeof bad - nb, " mean %s err %.3g;", h ? "f16" : "f32", e);
        e = MPSRUN(h, @[ @1, @(H), @(W), @(ci) ], cx, @[ @3, @3, @(ci), @(co) ], cw, cr, (size_t)OH * OW * co, ^MPSGraphTensor *(MPSGraph *g, MPSGraphTensor *a, MPSGraphTensor *b) {
            MPSGraphConvolution2DOpDescriptor *d = [MPSGraphConvolution2DOpDescriptor descriptorWithStrideInX:2 strideInY:2 dilationRateInX:1 dilationRateInY:1 groups:1 paddingLeft:1 paddingRight:1 paddingTop:1 paddingBottom:1
                paddingStyle:MPSGraphPaddingStyleExplicit dataLayout:MPSGraphTensorNamedDataLayoutNHWC weightsLayout:MPSGraphTensorNamedDataLayoutHWIO];
            return [g convolution2DWithSourceTensor:a weightsTensor:b descriptor:d name:nil]; });
        if (!(e <= tol)) nb += snprintf(bad + nb, sizeof bad - nb, " conv3x3s2 %s err %.3g;", h ? "f16" : "f32", e);
        if (nb >= (int)sizeof bad) nb = sizeof bad - 1;
    }
    free(x); free(sm); free(mean); free(cx); free(cw); free(cr);
    if (bad[0]) FAIL("MPSGraph layers wrong (relative max error):%s", bad);
    PASS("");
}
#define MPS_TESTS X(mpsgraph_layers)
