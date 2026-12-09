// Metal 270: speed of MetalPerformancePrimitives matmul2d / convolution2d (not part of "list"; run as `Resolve bench_mpp`).
// Prints GFLOP/s (2 x multiply-adds / time), best of 5 command buffers of 4 dispatches each, against a plain per-thread kernel.
#include <mach/mach_time.h>
#include "coop_proto.h"   // the cooperative-tensor prototypes the benchmark compiles against
static double bench_now(void) { static mach_timebase_info_data_t tb; if (!tb.denom) mach_timebase_info(&tb); return (double)mach_absolute_time() * tb.numer / tb.denom * 1e-9; }
static void t_bench_mpp(const char *T) {
    if (@available(macOS 26.0, *)) {
        const char *only = getenv("N48_BENCH");   // "mm", "cv", "coop" or nil = all
        const BOOL haveCoop = getenv("N48_BENCH_COOP") != NULL;
        id<MTL4Compiler> comp = [D newCompilerWithDescriptor:[MTL4CompilerDescriptor new] error:nil]; NEED(comp, "no MTL4 compiler");
        id<MTL4CommandQueue> q = [D newMTL4CommandQueue]; NEED(q, "no MTL4 queue");
        const BOOL bf = getenv("N48_BENCH_BF") != NULL;   // 271: bfloat only (half = 2)
        for (int half = bf ? 2 : 0; half < (bf ? 3 : 2); half++) {
            NSString *ty = half == 2 ? @"bfloat" : half ? @"half" : @"float";
            NSMutableString *src = [NSMutableString stringWithFormat:@"#include <metal_stdlib>\n#include <metal_tensor>\n#include <MetalPerformancePrimitives/MetalPerformancePrimitives.h>\nusing namespace metal;\nusing namespace mpp::tensor_ops;\n#define TY %@\n#define W4 %s\n", ty, getenv("N48_W4") ?: "1"];
            if (getenv("N48_PROTO")) [src appendString:kProtoSrc];
            [src appendString:
             @"kernel void bmm(tensor<device TY, dextents<int32_t, 2>> A [[buffer(0)]], tensor<device TY, dextents<int32_t, 2>> B [[buffer(1)]],\n"
              "                tensor<device float, dextents<int32_t, 2>> C [[buffer(2)]], uint2 tgid [[threadgroup_position_in_grid]]) {\n"
              "    constexpr auto d = matmul2d_descriptor(64, 32, static_cast<int>(dynamic_extent));\n"
              "    matmul2d<d, execution_simdgroups<4>> op;\n"
              "    auto mA = A.slice(0, tgid.y * 64); auto mB = B.slice(tgid.x * 32, 0); auto mC = C.slice(tgid.x * 32, tgid.y * 64);\n"
              "    op.run(mA, mB, mC);\n}\n"
              "kernel void bref(device const TY *a [[buffer(0)]], device const TY *b [[buffer(1)]], device float *c [[buffer(2)]], constant uint4 &dm [[buffer(3)]], uint2 g [[thread_position_in_grid]]) {\n"
              "    uint N = dm.y, K = dm.z; float acc = 0; for (uint k = 0; k < K; k++) acc += float(a[g.y * K + k]) * float(b[k * N + g.x]); c[g.y * N + g.x] = acc;\n}\n"
              "kernel void bcv(tensor<device TY, dextents<int32_t, 4>> A [[buffer(0)]], tensor<device TY, dextents<int32_t, 4>> W [[buffer(1)]],\n"
              "                tensor<device float, dextents<int32_t, 4>> O [[buffer(2)]], uint2 tg [[threadgroup_position_in_grid]]) {\n"
              "    constexpr auto d = convolution2d_descriptor(int4(64, 8, 8, 1), int4(64, 128, 128, 1), int2(3, 3), convolution2d_activation_layout::nhwc,\n"
              "        convolution2d_weights_layout::hwio, int2(1, 1), int2(1, 1), 1, false, convolution2d_descriptor::mode::multiply);\n"
              "    convolution2d<d, execution_simdgroups<4>> op;\n"
              "    auto Os = O.slice(0, (int)tg.x * 8, (int)tg.y * 8, 0);\n"
              "    op.set_offsets(int2((int)tg.x * 8, (int)tg.y * 8));\n"
              "    op.run(A, W, Os);\n}\n"];
            if (haveCoop) [src appendString:
             @"kernel void bco(tensor<device TY, dextents<int32_t, 2>> A [[buffer(0)]], tensor<device TY, dextents<int32_t, 2>> B [[buffer(1)]],\n"
              "                tensor<device float, dextents<int32_t, 2>> C [[buffer(2)]], uint2 tgid [[threadgroup_position_in_grid]]) {\n"
              "    constexpr auto d = matmul2d_descriptor(64, 32, static_cast<int>(dynamic_extent));\n"
              "    matmul2d<d, execution_simdgroups<4>> op;\n"
              "    auto mA = A.slice(0, tgid.y * 64); auto mB = B.slice(tgid.x * 32, 0); auto mC = C.slice(tgid.x * 32, tgid.y * 64);\n"
              "    auto cT = op.get_destination_cooperative_tensor<decltype(mA), decltype(mB), float>();\n"
              "    op.run(mA, mB, cT);\n"
              "    for (auto it = cT.begin(); it != cT.end(); it++) { if (cT.is_valid_element(it)) *it = max(*it, 0.0f); }\n"
              "    cT.store(mC);\n}\n"];
            if (only && !strcmp(only, "cin")) [src appendFormat:@"#define CIN_MODE %s\n", getenv("N48_CIN_MODE") ?: "3"];
            if (only && !strcmp(only, "cin")) [src appendString:
             @"kernel void bci(tensor<device TY, dextents<int32_t, 2>> A [[buffer(0)]], tensor<device TY, dextents<int32_t, 2>> B [[buffer(1)]],\n"
              "                tensor<device TY, dextents<int32_t, 2>> B2 [[buffer(2)]], tensor<device float, dextents<int32_t, 2>> C [[buffer(3)]],\n"
              "                tensor<device float, dextents<int32_t, 1>> R [[buffer(4)]], uint tg [[threadgroup_position_in_grid]]) {\n"
              "    constexpr auto d1 = matmul2d_descriptor(16, 32, 32);\n"
              "    matmul2d<d1, execution_simdgroup> op1;\n"
              "    auto c1 = op1.get_destination_cooperative_tensor<decltype(A), decltype(B), float>();\n"
              "    op1.run(A, B, c1);\n"
              "#if CIN_MODE == 0\n    c1.store(C.slice(0, (int)tg * 16)); return;\n#endif\n"
              "    constexpr auto d2 = matmul2d_descriptor(16, 16, 32);\n"
              "    matmul2d<d2, execution_simdgroup> op2;\n"
              "    auto l = op2.get_left_input_cooperative_tensor<float, TY, float>(c1);\n"
              "    auto c2 = op2.get_destination_cooperative_tensor<decltype(l), decltype(B2), float>();\n"
              "    op2.run(l, B2, c2);\n"
              "#if CIN_MODE == 1\n    c2.store(C.slice(0, (int)tg * 16)); return;\n#endif\n"
              "    auto r = op2.get_row_reduction_destination_cooperative_tensor<decltype(l), decltype(B2), float>();\n"
              "    reduce_rows(c2, r, reduction_operation::sum, 0.0f);\n"
              "    c2.store(C.slice(0, (int)tg * 16)); r.store(R.slice((int)tg * 16));\n}\n"
              "kernel void bcr(tensor<device TY, dextents<int32_t, 2>> A [[buffer(0)]], tensor<device TY, dextents<int32_t, 2>> B [[buffer(1)]],\n"
              "                tensor<device float, dextents<int32_t, 1>> R [[buffer(4)]], tensor<device float, dextents<int32_t, 1>> Cc [[buffer(3)]], uint tg [[threadgroup_position_in_grid]]) {\n"
              "    constexpr auto d = matmul2d_descriptor(64, 64, 32);\n"
              "    matmul2d<d, execution_simdgroup> op;\n"
              "    auto cT = op.get_destination_cooperative_tensor<decltype(A), decltype(B), float>();\n"
              "    op.run(A, B, cT);\n"
              "#if CIN_MODE != 0\n"
              "    auto r = op.get_row_reduction_destination_cooperative_tensor<decltype(A), decltype(B), float>(); reduce_rows(cT, r, reduction_operation::sum, 0.0f);\n"
              "    auto cc = op.get_column_reduction_destination_cooperative_tensor<decltype(A), decltype(B), float>(); reduce_columns(cT, cc, reduction_operation::max, -1e30f);\n"
              "    r.store(R.slice((int)tg * 64)); cc.store(Cc.slice((int)tg * 64));\n"
              "#else\n    if (cT.is_valid_element((uint16_t)0)) R[tg * 64] = cT[(uint16_t)0];\n#endif\n}\n"];
            NSError *err = nil; id<MTLLibrary> lib = [D newLibraryWithSource:src options:nil error:&err]; NEED(lib, "bench source does not compile: %s", err.localizedDescription.UTF8String ?: "?");
            id<MTLComputePipelineState> (^pipe)(NSString *) = ^id<MTLComputePipelineState>(NSString *n) { MTL4LibraryFunctionDescriptor *fd = [MTL4LibraryFunctionDescriptor new]; fd.name = n; fd.library = lib; MTL4ComputePipelineDescriptor *pd = [MTL4ComputePipelineDescriptor new]; pd.computeFunctionDescriptor = fd; NSError *e2 = nil; id<MTLComputePipelineState> r = [comp newComputePipelineStateWithDescriptor:pd compilerTaskOptions:nil error:&e2]; if (!r) printf("  %s: %s\n", n.UTF8String, e2.localizedDescription.UTF8String ?: "?"); return r; };
            const int es = half ? 2 : 4;
            void (^fill)(id<MTLBuffer>, float *, int, int, int) = ^(id<MTLBuffer> b, float *ref, int n, int mul, int mod) { for (int i = 0; i < n; i++) { float v = (float)((i * mul) % mod - mod / 2); if (ref) ref[i] = v; if (half == 2) { uint32_t u; memcpy(&u, &v, 4); ((uint16_t *)b.contents)[i] = (uint16_t)(u >> 16); } else if (half) ((uint16_t *)b.contents)[i] = m4t_half(v); else ((float *)b.contents)[i] = v; } };
            double (^run)(id<MTLComputePipelineState>, id<MTL4ArgumentTable>, MTLSize, MTLSize, NSArray *) = ^double(id<MTLComputePipelineState> p, id<MTL4ArgumentTable> t, MTLSize groups, MTLSize per, NSArray *res) {
                id<MTLResidencySet> rs = [D newResidencySetWithDescriptor:[MTLResidencySetDescriptor new] error:nil]; for (id x in res) [rs addAllocation:x]; [rs commit];
                double best = 1e9;
                for (int rep = 0; rep < 6; rep++) {
                    id<MTL4CommandAllocator> al = [D newCommandAllocator]; id<MTL4CommandBuffer> cmd = [D newCommandBuffer];
                    [cmd beginCommandBufferWithAllocator:al]; [cmd useResidencySet:rs]; id<MTL4ComputeCommandEncoder> e = [cmd computeCommandEncoder];
                    [e setComputePipelineState:p]; [e setArgumentTable:t];
                    for (int i = 0; i < 16; i++) [e dispatchThreadgroups:groups threadsPerThreadgroup:per];
                    [e endEncoding]; [cmd endCommandBuffer];
                    id<MTLSharedEvent> ev = [D newSharedEvent]; id<MTL4CommandBuffer> list[1] = { cmd };
                    const double t0 = bench_now(); [q commit:list count:1]; [q signalEvent:ev value:1];
                    if (![ev waitUntilSignaledValue:1 timeoutMS:120000]) return -1;
                    const double dt = (bench_now() - t0) / 16; if (rep && dt < best) best = dt;
                }
                return best;
            };
            MTL4ArgumentTableDescriptor *atd = [MTL4ArgumentTableDescriptor new]; atd.maxBufferBindCount = 4;
            if (!only || !strcmp(only, "mm") || !strcmp(only, "coop")) {
                enum { M = 1024, N = 1024, K = 1024 };
                id<MTLBuffer> ab = [D newBufferWithLength:M * K * es options:MTLResourceStorageModeShared], bb = [D newBufferWithLength:K * N * es options:MTLResourceStorageModeShared], cb = [D newBufferWithLength:M * N * 4 options:MTLResourceStorageModeShared], cr = [D newBufferWithLength:M * N * 4 options:MTLResourceStorageModeShared], dmb = [D newBufferWithLength:16 options:MTLResourceStorageModeShared];
                float *av = malloc(sizeof(float) * M * K), *bv = malloc(sizeof(float) * K * N); fill(ab, av, M * K, 7, 5); fill(bb, bv, K * N, 3, 7);
                ((uint32_t *)dmb.contents)[0] = M; ((uint32_t *)dmb.contents)[1] = N; ((uint32_t *)dmb.contents)[2] = K;
                MTLTensorDescriptor *(^td)(NSInteger, NSInteger, MTLTensorDataType) = ^(NSInteger d0, NSInteger d1, MTLTensorDataType t2) { MTLTensorDescriptor *x = [MTLTensorDescriptor new]; NSInteger dd[2] = { d0, d1 }, ss[2] = { 1, d0 }; x.dimensions = [[MTLTensorExtents alloc] initWithRank:2 values:dd]; x.strides = [[MTLTensorExtents alloc] initWithRank:2 values:ss]; x.dataType = t2; x.usage = MTLTensorUsageCompute; return x; };
                const MTLTensorDataType dt = half == 2 ? MTLTensorDataTypeBFloat16 : half ? MTLTensorDataTypeFloat16 : MTLTensorDataTypeFloat32;
                id<MTLTensor> tA = [ab newTensorWithDescriptor:td(K, M, dt) offset:0 error:&err], tB = [bb newTensorWithDescriptor:td(N, K, dt) offset:0 error:&err], tC = [cb newTensorWithDescriptor:td(N, M, MTLTensorDataTypeFloat32) offset:0 error:&err];
                NEED(tA && tB && tC, "no buffer tensors");
                id<MTL4ArgumentTable> t1 = [D newArgumentTableWithDescriptor:atd error:&err], t2 = [D newArgumentTableWithDescriptor:atd error:&err];
                [t1 setResource:tA.gpuResourceID atBufferIndex:0]; [t1 setResource:tB.gpuResourceID atBufferIndex:1]; [t1 setResource:tC.gpuResourceID atBufferIndex:2];
                [t2 setAddress:ab.gpuAddress atIndex:0]; [t2 setAddress:bb.gpuAddress atIndex:1]; [t2 setAddress:cr.gpuAddress atIndex:2]; [t2 setAddress:dmb.gpuAddress atIndex:3];
                NSArray *res = @[ ab, bb, cb, cr, dmb, tA, tB, tC ]; const double flop = 2.0 * M * N * K * 1e-9;
                int (^check)(const char *, const float *, BOOL) = ^int(const char *what, const float *c, BOOL relu) { int bad = 0; for (int s = 0; s < 4000; s++) { int m = (s * 131) % M, n = (s * 977) % N; float w = 0; for (int k = 0; k < K; k++) w += av[m * K + k] * bv[k * N + n]; if (relu && w < 0) w = 0; if (c[m * N + n] != w && bad++ < 3) printf("  %s C[%d, %d] = %g, expected %g\n", what, n, m, c[m * N + n], w); } return bad; };
                if (!only || strcmp(only, "coop")) {
                    id<MTLComputePipelineState> p = pipe(@"bmm"), pr = pipe(@"bref"); NEED(p && pr, "no bench pipelines");
                    memset(cb.contents, 0x7f, M * N * 4);
                    const double a = run(p, t1, MTLSizeMake(N / 32, M / 64, 1), MTLSizeMake(128, 1, 1), res); const int bad = check("matmul2d", cb.contents, NO);
                    const double b = run(pr, t2, MTLSizeMake(N / 16, M / 8, 1), MTLSizeMake(16, 8, 1), res); const int badr = check("plain", cr.contents, NO);
                    printf("  matmul2d %s 1024^3: %.2f ms = %.0f GFLOP/s (%d wrong); plain kernel %.2f ms = %.0f GFLOP/s (%d wrong)\n", ty.UTF8String, a * 1e3, flop / a, bad, b * 1e3, flop / b, badr);
                    if (bad || badr) gFails++;
                    if (getenv("N48_PROTO")) { id<MTLComputePipelineState> pp = pipe(@"bpro"); NEED(pp, "no prototype pipeline"); memset(cr.contents, 0x7f, M * N * 4);
                        const double x = run(pp, t2, MTLSizeMake(N / 32, M / 64, 1), MTLSizeMake(128, 1, 1), res); const int bx = check("proto", cr.contents, NO);
                        printf("  prototype %s: %.2f ms = %.0f GFLOP/s (%d wrong)\n", ty.UTF8String, x * 1e3, flop / x, bx); }
                }
                if (haveCoop && (!only || !strcmp(only, "coop"))) {
                    id<MTLComputePipelineState> p = pipe(@"bco"); NEED(p, "no cooperative bench pipeline");
                    memset(cb.contents, 0x7f, M * N * 4);
                    const double a = run(p, t1, MTLSizeMake(N / 32, M / 64, 1), MTLSizeMake(128, 1, 1), res); const int bad = check("cooperative", cb.contents, YES);
                    printf("  matmul2d cooperative + relu %s 1024^3: %.2f ms = %.0f GFLOP/s (%d wrong)\n", ty.UTF8String, a * 1e3, flop / a, bad);
                    if (bad) gFails++;
                }
                free(av); free(bv);
            }
            if (only && !strcmp(only, "cin")) {
                // one SIMD group per threadgroup: 16x32x32 matmul into a cooperative destination, that destination as the left input of a
                // 16x16x32 matmul (cooperative input), reduce_rows of the result; every threadgroup has the same inputs
                enum { G = 8192, M = 16, N1 = 32, K1 = 32, N2 = 16 };
                id<MTLBuffer> ab = [D newBufferWithLength:K1 * M * es options:MTLResourceStorageModeShared], bb = [D newBufferWithLength:N1 * K1 * es options:MTLResourceStorageModeShared], b2b = [D newBufferWithLength:N2 * N1 * es options:MTLResourceStorageModeShared];
                id<MTLBuffer> cb = [D newBufferWithLength:N2 * M * G * 4 options:MTLResourceStorageModeShared], rb = [D newBufferWithLength:M * G * 4 options:MTLResourceStorageModeShared];
                float av[K1 * M], bv[N1 * K1], b2v[N2 * N1]; fill(ab, av, K1 * M, 7, 5); fill(bb, bv, N1 * K1, 3, 7); fill(b2b, b2v, N2 * N1, 5, 3);
                memset(cb.contents, 0x7f, N2 * M * G * 4); memset(rb.contents, 0x7f, M * G * 4);
                MTLTensorDescriptor *(^td)(NSInteger, NSInteger, MTLTensorDataType) = ^(NSInteger d0, NSInteger d1, MTLTensorDataType t2) { MTLTensorDescriptor *x = [MTLTensorDescriptor new]; NSInteger dd[2] = { d0, d1 }, ss[2] = { 1, d0 }; x.dimensions = [[MTLTensorExtents alloc] initWithRank:d1 ? 2 : 1 values:dd]; x.strides = [[MTLTensorExtents alloc] initWithRank:d1 ? 2 : 1 values:ss]; x.dataType = t2; x.usage = MTLTensorUsageCompute; return x; };
                const MTLTensorDataType dt = half == 2 ? MTLTensorDataTypeBFloat16 : half ? MTLTensorDataTypeFloat16 : MTLTensorDataTypeFloat32;
                id<MTLTensor> tA = [ab newTensorWithDescriptor:td(K1, M, dt) offset:0 error:&err], tB = [bb newTensorWithDescriptor:td(N1, K1, dt) offset:0 error:&err], tB2 = [b2b newTensorWithDescriptor:td(N2, N1, dt) offset:0 error:&err];
                id<MTLTensor> tC = [cb newTensorWithDescriptor:td(N2, M * G, MTLTensorDataTypeFloat32) offset:0 error:&err], tR = [rb newTensorWithDescriptor:td(M * G, 0, MTLTensorDataTypeFloat32) offset:0 error:&err];
                NEED(tA && tB && tB2 && tC && tR, "no cooperative-input bench tensors");
                MTL4ArgumentTableDescriptor *atd5 = [MTL4ArgumentTableDescriptor new]; atd5.maxBufferBindCount = 5;
                id<MTL4ArgumentTable> t1 = [D newArgumentTableWithDescriptor:atd5 error:&err];
                [t1 setResource:tA.gpuResourceID atBufferIndex:0]; [t1 setResource:tB.gpuResourceID atBufferIndex:1]; [t1 setResource:tB2.gpuResourceID atBufferIndex:2]; [t1 setResource:tC.gpuResourceID atBufferIndex:3]; [t1 setResource:tR.gpuResourceID atBufferIndex:4];
                id<MTLComputePipelineState> p = pipe(@"bci"); NEED(p, "no cooperative-input bench pipeline");
                const double a = run(p, t1, MTLSizeMake(G, 1, 1), MTLSizeMake(32, 1, 1), @[ ab, bb, b2b, cb, rb, tA, tB, tB2, tC, tR ]);
                float c1[M * N1], c2[M * N2], r[M]; int bad = 0;
                for (int m = 0; m < M; m++) for (int n = 0; n < N1; n++) { float w = 0; for (int k = 0; k < K1; k++) w += av[m * K1 + k] * bv[k * N1 + n]; c1[m * N1 + n] = w; }
                for (int m = 0; m < M; m++) { r[m] = 0; for (int n = 0; n < N2; n++) { float w = 0; for (int k = 0; k < N1; k++) w += c1[m * N1 + k] * b2v[k * N2 + n]; c2[m * N2 + n] = w; r[m] += w; } }
                const float *co = cb.contents, *ro = rb.contents;
                for (int g = 0; g < G; g += 97) for (int m = 0; m < M; m++) { if (fabsf(ro[g * M + m] - r[m]) > 1e-3f * fmaxf(1.0f, fabsf(r[m])) && bad++ < 3) printf("  R[%d] = %g, expected %g\n", g * M + m, ro[g * M + m], r[m]);
                    for (int n = 0; n < N2; n++) if (co[(g * M + m) * N2 + n] != c2[m * N2 + n] && bad++ < 3) printf("  C[%d, %d] = %g, expected %g\n", n, g * M + m, co[(g * M + m) * N2 + n], c2[m * N2 + n]); }
                const double flop = 2.0 * G * (M * N1 * K1 + M * N2 * N1) * 1e-9;
                {   // 64 x 64 destination (128 elements per lane): reduce_rows + reduce_columns, against the matmul alone (N48_CIN_MODE=0)
                    enum { M3 = 64, N3 = 64, K3 = 32 };
                    id<MTLBuffer> a3 = [D newBufferWithLength:K3 * M3 * es options:MTLResourceStorageModeShared], b3 = [D newBufferWithLength:N3 * K3 * es options:MTLResourceStorageModeShared];
                    id<MTLBuffer> r3 = [D newBufferWithLength:M3 * G * 4 options:MTLResourceStorageModeShared], c3 = [D newBufferWithLength:N3 * G * 4 options:MTLResourceStorageModeShared];
                    float a3v[K3 * M3], b3v[N3 * K3]; fill(a3, a3v, K3 * M3, 7, 5); fill(b3, b3v, N3 * K3, 3, 7);
                    id<MTLTensor> tA3 = [a3 newTensorWithDescriptor:td(K3, M3, dt) offset:0 error:&err], tB3 = [b3 newTensorWithDescriptor:td(N3, K3, dt) offset:0 error:&err];
                    id<MTLTensor> tR3 = [r3 newTensorWithDescriptor:td(M3 * G, 0, MTLTensorDataTypeFloat32) offset:0 error:&err], tC3 = [c3 newTensorWithDescriptor:td(N3 * G, 0, MTLTensorDataTypeFloat32) offset:0 error:&err];
                    id<MTL4ArgumentTable> t3 = [D newArgumentTableWithDescriptor:atd5 error:&err];
                    [t3 setResource:tA3.gpuResourceID atBufferIndex:0]; [t3 setResource:tB3.gpuResourceID atBufferIndex:1]; [t3 setResource:tC3.gpuResourceID atBufferIndex:3]; [t3 setResource:tR3.gpuResourceID atBufferIndex:4];
                    id<MTLComputePipelineState> p3 = pipe(@"bcr"); NEED(p3, "no reduction bench pipeline");
                    const double a3t = run(p3, t3, MTLSizeMake(G, 1, 1), MTLSizeMake(32, 1, 1), @[ a3, b3, r3, c3, tA3, tB3, tR3, tC3 ]);
                    int bad3 = 0; const float *ro3 = r3.contents, *co3 = c3.contents;
                    if (strcmp(getenv("N48_CIN_MODE") ?: "3", "0")) for (int g = 0; g < G; g += 331) { float mx[N3]; for (int n = 0; n < N3; n++) mx[n] = -1e30f;
                        for (int m = 0; m < M3; m++) { float sum = 0; for (int n = 0; n < N3; n++) { float w = 0; for (int k = 0; k < K3; k++) w += a3v[m * K3 + k] * b3v[k * N3 + n]; sum += w; if (w > mx[n]) mx[n] = w; }
                            if (ro3[g * M3 + m] != sum && bad3++ < 3) printf("  R3[%d] = %g, expected %g\n", m, ro3[g * M3 + m], sum); }
                        for (int n = 0; n < N3; n++) if (co3[g * N3 + n] != mx[n] && bad3++ < 3) printf("  C3[%d] = %g, expected %g\n", n, co3[g * N3 + n], mx[n]); }
                    printf("  64x64x32 matmul + reduce_rows + reduce_columns %s: %.1f ns per group (%d wrong)\n", ty.UTF8String, a3t * 1e9 / G, bad3);
                    if (bad3) gFails++;
                }
                printf("  cooperative input + reduce_rows %s (%d SIMD groups): %.3f ms = %.0f GFLOP/s, %.1f ns per group (%d wrong)\n", ty.UTF8String, G, a * 1e3, flop / a, a * 1e9 / G, bad);
                if (bad) gFails++;
            }
            if (!only || !strcmp(only, "cv")) {
                enum { C = 64, W = 128, H = 128, O = 64 };
                const NSInteger da[4] = { C, W, H, 1 }, dw[4] = { O, C, 3, 3 }, dd[4] = { O, W, H, 1 };
                MTLTensorDescriptor *(^td)(const NSInteger *, MTLTensorDataType) = ^(const NSInteger *dm, MTLTensorDataType t2) { MTLTensorDescriptor *x = [MTLTensorDescriptor new]; NSInteger ss[4] = { 1, dm[0], dm[0] * dm[1], dm[0] * dm[1] * dm[2] }; x.dimensions = [[MTLTensorExtents alloc] initWithRank:4 values:dm]; x.strides = [[MTLTensorExtents alloc] initWithRank:4 values:ss]; x.dataType = t2; x.usage = MTLTensorUsageCompute; return x; };
                id<MTLBuffer> ab = [D newBufferWithLength:C * W * H * es options:MTLResourceStorageModeShared], wb = [D newBufferWithLength:O * C * 9 * es options:MTLResourceStorageModeShared], ob = [D newBufferWithLength:O * W * H * 4 options:MTLResourceStorageModeShared];
                float *av = malloc(sizeof(float) * C * W * H), *wv = malloc(sizeof(float) * O * C * 9); fill(ab, av, C * W * H, 7, 5); fill(wb, wv, O * C * 9, 5, 7);
                memset(ob.contents, 0x7f, O * W * H * 4);
                const MTLTensorDataType dt = half == 2 ? MTLTensorDataTypeBFloat16 : half ? MTLTensorDataTypeFloat16 : MTLTensorDataTypeFloat32;
                id<MTLTensor> tA = [ab newTensorWithDescriptor:td(da, dt) offset:0 error:&err], tW = [wb newTensorWithDescriptor:td(dw, dt) offset:0 error:&err], tO = [ob newTensorWithDescriptor:td(dd, MTLTensorDataTypeFloat32) offset:0 error:&err];
                NEED(tA && tW && tO, "no conv tensors");
                id<MTL4ArgumentTable> t1 = [D newArgumentTableWithDescriptor:atd error:&err];
                [t1 setResource:tA.gpuResourceID atBufferIndex:0]; [t1 setResource:tW.gpuResourceID atBufferIndex:1]; [t1 setResource:tO.gpuResourceID atBufferIndex:2];
                id<MTLComputePipelineState> p = pipe(@"bcv"); NEED(p, "no conv bench pipeline");
                const double a = run(p, t1, MTLSizeMake(W / 8, H / 8, 1), MTLSizeMake(128, 1, 1), @[ ab, wb, ob, tA, tW, tO ]);
                const float *o = ob.contents; int bad = 0;
                for (int s = 0; s < 3000; s++) { int oc = (s * 7) % O, x = (s * 131) % W, y = (s * 977) % H; float w = 0;
                    for (int ky = 0; ky < 3; ky++) { int sy = y + ky - 1; if (sy < 0 || sy >= H) continue; for (int kx = 0; kx < 3; kx++) { int sx = x + kx - 1; if (sx < 0 || sx >= W) continue; for (int c = 0; c < C; c++) w += av[c + C * (sx + W * sy)] * wv[oc + O * (c + C * (kx + 3 * ky))]; } }
                    if (o[oc + O * (x + W * y)] != w && bad++ < 3) printf("  conv D[%d, %d, %d] = %g, expected %g\n", oc, x, y, o[oc + O * (x + W * y)], w); }
                const double flop = 2.0 * O * W * H * C * 9 * 1e-9;
                printf("  convolution2d %s 3x3 64->64 128x128: %.2f ms = %.0f GFLOP/s (%d wrong)\n", ty.UTF8String, a * 1e3, flop / a, bad);
                if (bad) gFails++; free(av); free(wv);
            }
        }
        if (gFails) FAIL("wrong results (see above)"); else PASS(" (speed lines above)");
    } else SKIP("needs macOS 26");
}
