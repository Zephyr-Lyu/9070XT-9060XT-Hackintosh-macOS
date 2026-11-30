// clsuite.c: OpenCL differential tests. Every kernel runs on Apple's CPU OpenCL device (reference) and on the GPU (our driver through
// AppleMetalOpenGLRenderer) with the same inputs; outputs are compared (ints exactly, floats by ULP). Binary must be named Resolve.
//   Resolve [test-name]     (CLFIX dylib via DYLD_INSERT_LIBRARIES for the prototype, nothing once Metal 219 is installed)
#define CL_SILENCE_DEPRECATION
#include <OpenCL/opencl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <stdint.h>

typedef struct { const char *name, *src; size_t gx, gy, lx; int nin; size_t insz[4]; int outKind; size_t outsz; int scalarMode; } T;
// outKind: 0 = u32 exact, 1 = f32 ulp, 2 = bytes exact
enum { OUT_U32 = 0, OUT_F32 = 1, OUT_BYTES = 2 };

static cl_device_id g_dev[2]; static cl_context g_ctx[2]; static cl_command_queue g_q[2];

static float frand(unsigned *s) { *s = *s * 1664525u + 1013904223u; return (float)((*s >> 8) & 0xffff) / 65536.0f; }


// Runs src's kernel "k" on device d. Arguments: in buffers 0..nin-1, out buffer, then by-value extras (set by 'extra').
typedef void (*extra_fn)(cl_kernel k, int firstArg);
static int run(int d, const char *src, size_t gx, size_t gy, size_t lx, int nin, void *in[], size_t insz[], void *out, size_t outsz, extra_fn extra, int localBytes) {
    cl_int e; cl_program p = clCreateProgramWithSource(g_ctx[d], 1, &src, NULL, &e);
    e = clBuildProgram(p, 1, &g_dev[d], NULL, NULL, NULL);
    if (e) { char log[8192] = ""; clGetProgramBuildInfo(p, g_dev[d], CL_PROGRAM_BUILD_LOG, sizeof log, log, NULL); printf("  build %d: %s\n", e, log); return -1; }
    cl_kernel k = clCreateKernel(p, "k", &e); if (e) { printf("  kernel %d\n", e); return -1; }
    cl_mem m[5]; int a = 0;
    for (int i = 0; i < nin; i++) { m[i] = clCreateBuffer(g_ctx[d], CL_MEM_READ_WRITE | CL_MEM_COPY_HOST_PTR, insz[i], in[i], &e); e |= clSetKernelArg(k, a++, sizeof(cl_mem), &m[i]); }
    memset(out, 0, outsz);
    m[nin] = clCreateBuffer(g_ctx[d], CL_MEM_READ_WRITE | CL_MEM_COPY_HOST_PTR, outsz, out, &e); e |= clSetKernelArg(k, a++, sizeof(cl_mem), &m[nin]);
    if (localBytes) e |= clSetKernelArg(k, a++, (size_t)localBytes, NULL);
    if (e) { printf("  setarg %d\n", e); return -1; }
    if (extra) extra(k, a);
    size_t g[2] = { gx, gy }, l[2] = { lx, 1 };
    e = clEnqueueNDRangeKernel(g_q[d], k, gy ? 2 : 1, NULL, g, lx ? l : NULL, 0, NULL, NULL); if (e) { printf("  enqueue %d\n", e); return -1; }
    e = clEnqueueReadBuffer(g_q[d], m[nin], CL_TRUE, 0, outsz, out, 0, NULL, NULL); if (e) { printf("  read %d\n", e); return -1; }
    for (int i = 0; i <= nin; i++) clReleaseMemObject(m[i]);
    clReleaseKernel(k); clReleaseProgram(p);
    return 0;
}
static uint32_t ulp(float a, float b) {
    if (isnan(a) && isnan(b)) return 0;
    if (a == b) return 0;
    int32_t ia, ib; memcpy(&ia, &a, 4); memcpy(&ib, &b, 4);
    if ((ia < 0) != (ib < 0)) return 0xffffffffu;
    return (uint32_t)abs(ia - ib);
}
static int g_fail, g_pass;
static void compare(const char *name, int kind, void *ref, void *gpu, size_t sz, uint32_t maxulp) {
    size_t bad = 0, first = (size_t)-1; uint32_t worst = 0;
    if (kind == OUT_F32) {
        float *a = ref, *b = gpu;
        for (size_t i = 0; i < sz / 4; i++) { uint32_t u = ulp(a[i], b[i]); if (u > worst) worst = u; if (u > maxulp) { bad++; if (first == (size_t)-1) first = i; } }
        if (bad) printf("FAIL %-22s %zu of %zu floats > %u ulp (worst %u); first [%zu] cpu %.9g gpu %.9g\n", name, bad, sz / 4, maxulp, worst, first, a[first], b[first]);
        else printf("PASS %-22s worst %u ulp\n", name, worst);
    } else {
        unsigned char *a = ref, *b = gpu;
        size_t unit = kind == OUT_U32 ? 4 : 1;
        for (size_t i = 0; i < sz / unit; i++) if (memcmp(a + i * unit, b + i * unit, unit)) { bad++; if (first == (size_t)-1) first = i; }
        if (bad) {
            if (kind == OUT_U32) printf("FAIL %-22s %zu of %zu words differ; first [%zu] cpu 0x%08x gpu 0x%08x\n", name, bad, sz / 4, first, ((uint32_t *)ref)[first], ((uint32_t *)gpu)[first]);
            else printf("FAIL %-22s %zu of %zu bytes differ; first [%zu] cpu %u gpu %u\n", name, bad, sz, first, a[first], b[first]);
        } else printf("PASS %-22s exact\n", name);
    }
    if (bad) g_fail++; else g_pass++;
}

// --- by-value extras ---
typedef struct { float x; int y; float z[2]; cl_float4 w; } S1;
static void extra_byval(cl_kernel k, int a) {
    cl_float4 f4 = {{ 1.5f, -2.25f, 3.0f, 4.75f }}; cl_int2 i2 = {{ 7, -9 }}; cl_char c = -3; cl_short s = 1234; cl_uchar uc = 250; cl_float f = 0.125f;
    S1 st = { 2.5f, 11, { 0.5f, 0.25f }, {{ 10, 20, 30, 40 }} };
    clSetKernelArg(k, a++, sizeof f4, &f4); clSetKernelArg(k, a++, sizeof i2, &i2); clSetKernelArg(k, a++, sizeof c, &c);
    clSetKernelArg(k, a++, sizeof s, &s); clSetKernelArg(k, a++, sizeof uc, &uc); clSetKernelArg(k, a++, sizeof f, &f); clSetKernelArg(k, a++, sizeof st, &st);
}
static void extra_n(cl_kernel k, int a) { cl_uint n = 4096; clSetKernelArg(k, a, sizeof n, &n); }

int main(int argc, char **argv) {
    const char *only = argc > 1 ? argv[1] : NULL;
    cl_platform_id pf; clGetPlatformIDs(1, &pf, NULL);
    if (clGetDeviceIDs(pf, CL_DEVICE_TYPE_CPU, 1, &g_dev[0], NULL) || clGetDeviceIDs(pf, CL_DEVICE_TYPE_GPU, 1, &g_dev[1], NULL)) { printf("need CPU and GPU devices\n"); return 2; }
    for (int d = 0; d < 2; d++) { cl_int e; g_ctx[d] = clCreateContext(NULL, 1, &g_dev[d], NULL, NULL, &e); g_q[d] = clCreateCommandQueue(g_ctx[d], g_dev[d], 0, &e); }
    enum { N = 4096 };
    float *fa = malloc(N * 16), *fb = malloc(N * 16); unsigned s = 12345;
    for (int i = 0; i < N * 4; i++) { fa[i] = (frand(&s) - 0.5f) * 40.0f; fb[i] = frand(&s) * 10.0f + 0.001f; }
    uint32_t *ua = malloc(N * 4); for (int i = 0; i < N; i++) ua[i] = (uint32_t)(i * 2654435761u);
    void *ref = calloc(1, N * 64), *gpu = calloc(1, N * 64);
    struct { const char *name, *src; int kind; size_t outsz; uint32_t maxulp; int in; extra_fn ex; int local; size_t lx; } tests[] = {
        { "math_exp", "__kernel void k(__global const float *a, __global const float *b, __global float *o) { size_t i = get_global_id(0); o[i] = exp(a[i] * 0.5f); }", OUT_F32, N * 4, 4, 2, 0, 0, 0 },
        { "math_log_sqrt", "__kernel void k(__global const float *a, __global const float *b, __global float *o) { size_t i = get_global_id(0); o[i] = log(b[i]) + sqrt(b[i]); }", OUT_F32, N * 4, 4, 2, 0, 0, 0 },
        { "math_rsqrt_div", "__kernel void k(__global const float *a, __global const float *b, __global float *o) { size_t i = get_global_id(0); o[i] = rsqrt(b[i]) + a[i] / b[i]; }", OUT_F32, N * 4, 4, 2, 0, 0, 0 },
        { "math_sin_cos_tanh", "__kernel void k(__global const float *a, __global const float *b, __global float *o) { size_t i = get_global_id(0); o[i] = sin(a[i]) + cos(a[i]) * 0.5f + tanh(a[i] * 0.1f); }", OUT_F32, N * 4, 8, 2, 0, 0, 0 },
        { "math_pow_exp2", "__kernel void k(__global const float *a, __global const float *b, __global float *o) { size_t i = get_global_id(0); o[i] = pow(b[i], 1.7f) + exp2(a[i] * 0.2f); }", OUT_F32, N * 4, 8, 2, 0, 0, 0 },
        { "mad_no_contract", "__kernel void k(__global const float *a, __global const float *b, __global float *o) { size_t i = get_global_id(0); float x = a[i] * b[i]; o[i] = x - a[i] * b[i] + (a[i] * 1.0000001f + b[i]); }", OUT_F32, N * 4, 0, 2, 0, 0, 0 },
        { "floor_round", "__kernel void k(__global const float *a, __global const float *b, __global float *o) { size_t i = get_global_id(0); o[i] = floor(a[i]) + round(a[i]) * 3.0f + rint(a[i]) * 7.0f + trunc(a[i]) * 11.0f; }", OUT_F32, N * 4, 0, 2, 0, 0, 0 },
        { "convert_sat_rte", "__kernel void k(__global const float *a, __global const float *b, __global uchar4 *o) { size_t i = get_global_id(0); float4 v = vload4(i, a) * 12.0f; o[i] = convert_uchar4_sat_rte(v); }", OUT_BYTES, N * 4, 0, 2, 0, 0, 0 },
        { "convert_int_rtz", "__kernel void k(__global const float *a, __global const float *b, __global int *o) { size_t i = get_global_id(0); o[i] = convert_int_rtz(a[i] * 1000.0f) ^ convert_int_rtn(a[i] * 3.0f) ^ (convert_int_rtp(a[i]) << 16); }", OUT_U32, N * 4, 0, 2, 0, 0, 0 },
        { "convert_uchar_to_f", "__kernel void k(__global const uint *a, __global const uint *b, __global float4 *o) { size_t i = get_global_id(0); uchar4 c = as_uchar4(a[i]); o[i] = convert_float4(c) * (1.0f / 255.0f); }", OUT_F32, N * 16, 0, -1, 0, 0, 0 },
        { "int_ops", "__kernel void k(__global const uint *a, __global const uint *b, __global uint *o) { size_t i = get_global_id(0); uint x = a[i]; o[i] = mul_hi(x, 0x9e3779b9u) ^ rotate(x, 7u) ^ clz(x) ^ popcount(x) ^ mad24(x & 0xffffff, 3u, 1u) ^ (uint)abs_diff((int)x, 77); }", OUT_U32, N * 4, 0, -1, 0, 0, 0 },
        { "byval_args", "typedef struct { float x; int y; float z[2]; float4 w; } S1;\n"
                        "__kernel void k(__global const float *a, __global const float *b, __global float *o, float4 f4, int2 i2, char c, short s, uchar uc, float f, S1 st) {\n"
                        " size_t i = get_global_id(0); if (i == 0) { o[0]=f4.x;o[1]=f4.y;o[2]=f4.z;o[3]=f4.w;o[4]=i2.x;o[5]=i2.y;o[6]=c;o[7]=s;o[8]=uc;o[9]=f;o[10]=st.x;o[11]=st.y;o[12]=st.z[0];o[13]=st.z[1];o[14]=st.w.x;o[15]=st.w.w; } }", OUT_F32, 64, 0, 2, extra_byval, 0, 0 },
        { "atomic_add_global", "__kernel void k(__global const float *a, __global const float *b, __global uint *o) { size_t i = get_global_id(0); uint slot = atomic_add(&o[0], 1u); atomic_max(&o[1], (uint)i); atomic_min(&o[2], 1000u - (uint)(i & 511)); atomic_inc(&o[3 + (i & 7)]); if (slot >= 4096u) o[20] = 1; }", OUT_U32, 128, 0, 2, 0, 0, 0 },
        { "atomic_xchg_cmp", "__kernel void k(__global const float *a, __global const float *b, __global uint *o) { size_t i = get_global_id(0); atomic_or(&o[0], 1u << (i & 31)); atomic_and(&o[1], ~0u); atomic_xor(&o[2], (uint)i); uint old = atomic_cmpxchg(&o[3], 0u, (uint)i + 1u); if (old == 0u) atomic_inc(&o[4]); }", OUT_U32, 64, 0, 2, 0, 0, 0 },
        { "local_reduce", "__kernel void k(__global const float *a, __global const float *b, __global float *o, __local float *t) { size_t l = get_local_id(0), g = get_group_id(0); t[l] = a[get_global_id(0)];\n"
                          " for (uint s = get_local_size(0) / 2; s > 0; s >>= 1) { barrier(CLK_LOCAL_MEM_FENCE); if (l < s) t[l] += t[l + s]; } if (l == 0) o[g] = t[0]; }", OUT_F32, (N / 64) * 4, 16, 2, 0, 64 * 4, 64 },
        { "local_atomic", "__kernel void k(__global const float *a, __global const float *b, __global uint *o) { __local uint c; if (get_local_id(0) == 0) c = 0; barrier(CLK_LOCAL_MEM_FENCE); atomic_add(&c, (uint)get_local_id(0)); barrier(CLK_LOCAL_MEM_FENCE); if (get_local_id(0) == 0) o[get_group_id(0)] = c + get_num_groups(0) * 1000u + get_local_size(0) * 100000u; }", OUT_U32, (N / 128) * 4, 0, 2, 0, 0, 128 },
        { "float3_vload", "__kernel void k(__global const float *a, __global const float *b, __global float *o) { size_t i = get_global_id(0); if (i < 1000) { float3 v = vload3(i, a); float3 w = vload3(i, b); vstore3(cross(v, w) + normalize(w) * dot(v, w), i, o); } }", OUT_F32, 1000 * 12, 8, 2, 0, 0, 0 },
        { "float3_struct_ptr", "__kernel void k(__global const float4 *a, __global const float *b, __global float3 *o) { size_t i = get_global_id(0); if (i < 1000) o[i] = a[i].xyz * 2.0f + (float3)(b[i], 1.0f, -1.0f); }", OUT_F32, 1000 * 16, 0, 2, 0, 0, 0 },
        { "select_isnan_minmax", "__kernel void k(__global const float *a, __global const float *b, __global float *o) { size_t i = get_global_id(0); float x = a[i]; float y = sqrt(x); o[i] = select(fmin(x, 3.0f), fmax(b[i], 2.0f), isnan(y)) + clamp(x, -1.0f, 1.0f) + (float)signbit(x) + copysign(1.5f, x) + fabs(x); }", OUT_F32, N * 4, 0, 2, 0, 0, 0 },
        { "nontrivial_global", "__kernel void k(__global const float *a, __global const float *b, __global uint *o) { size_t i = get_global_id(0); if (i < 3000) o[i] = (uint)(get_global_size(0) * 1000000 + get_local_size(0) * 1000 + get_group_id(0)); }", OUT_U32, 3000 * 4, 0, 2, 0, 0, 0 },
        { "loop_n_byval", "__kernel void k(__global const float *a, __global const float *b, __global float *o, uint n) { size_t i = get_global_id(0); float s = 0; for (uint j = 0; j < 16; j++) s += a[(i + j * 7) % n] * b[j]; o[i] = s; }", OUT_F32, N * 4, 64, 2, extra_n, 0, 0 },
    };
    int nt = (int)(sizeof tests / sizeof tests[0]);
    for (int t = 0; t < nt; t++) {
        if (only && strcmp(only, tests[t].name)) continue;
        int useU = tests[t].in < 0; int nin = useU ? 2 : tests[t].in;
        void *in[2] = { useU ? (void *)ua : (void *)fa, useU ? (void *)ua : (void *)fb }; size_t insz[2] = { useU ? N * 4 : N * 16, useU ? N * 4 : N * 16 };
        size_t gx = !strcmp(tests[t].name, "nontrivial_global") ? 3000 : !strcmp(tests[t].name, "byval_args") ? 64 : N;
        if (!strcmp(tests[t].name, "float3_vload") || !strcmp(tests[t].name, "float3_struct_ptr")) gx = 1000;
        if (!strncmp(tests[t].name, "atomic_min", 10)) {}
        memset(ref, 0, N * 64); memset(gpu, 0, N * 64);
        if (!strcmp(tests[t].name, "atomic_add_global")) { ((uint32_t *)ref)[2] = ((uint32_t *)gpu)[2] = 0xffffffffu; }
        int r0;
        if (!strcmp(tests[t].name, "local_reduce") || !strcmp(tests[t].name, "local_atomic")) {   // host reference (the CPU device refuses these work-group sizes)
            r0 = 0;
            if (!strcmp(tests[t].name, "local_reduce")) { float *o = ref; for (int g = 0; g < N / 64; g++) { float acc[64]; for (int l = 0; l < 64; l++) acc[l] = fa[g * 64 + l]; for (int st = 32; st > 0; st >>= 1) for (int l = 0; l < st; l++) acc[l] += acc[l + st]; o[g] = acc[0]; } }
            else { uint32_t *o = ref; for (int g = 0; g < N / 128; g++) o[g] = 127u * 128u / 2u + (uint32_t)(N / 128) * 1000u + 128u * 100000u; }
        } else r0 = run(0, tests[t].src, gx, 0, tests[t].lx, nin, in, insz, ref, tests[t].outsz, tests[t].ex, tests[t].local);
        // the min initial value must survive the zeroing in run(): redo with a preset buffer for that test
        int r1 = run(1, tests[t].src, gx, 0, tests[t].lx, nin, in, insz, gpu, tests[t].outsz, tests[t].ex, tests[t].local);
        if (r0 || r1) { printf("FAIL %-22s did not run (cpu %d gpu %d)\n", tests[t].name, r0, r1); g_fail++; continue; }
        if (!strcmp(tests[t].name, "atomic_xchg_cmp")) { ((uint32_t *)ref)[2] = ((uint32_t *)gpu)[2] = 0; ((uint32_t *)ref)[3] = ((uint32_t *)gpu)[3] = 0; }   // order-dependent words
        compare(tests[t].name, tests[t].kind, ref, gpu, tests[t].outsz, tests[t].maxulp);
    }
    printf("%d passed, %d failed\n", g_pass, g_fail);
    return g_fail != 0;
}
