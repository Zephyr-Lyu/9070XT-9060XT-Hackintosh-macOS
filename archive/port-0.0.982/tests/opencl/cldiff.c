// cldiff.dylib: OpenCL differential replay. Injected (DYLD_INSERT_LIBRARIES) into an OpenCL application; for every
// clEnqueueNDRangeKernel of a kernel whose name matches CLDIFF_KERNELS (comma list; "*" = all buffer-only kernels) it
//   1. reads every buffer argument before the launch, 2. lets the real (GPU) launch run and reads them again,
//   3. compiles the same program source on Apple's CPU OpenCL device, runs the kernel there on the "before" copies,
//   4. compares each buffer the GPU changed: floats by relative error, other bytes exactly. One line per launch.
// CLDIFF_MAX = launches to check (default 200). Output to stderr, lines start with "CLDIFF".
#define CL_SILENCE_DEPRECATION
#include <OpenCL/opencl.h>
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <pthread.h>

#define INTERPOSE(_new, _old) __attribute__((used)) static struct { const void *n; const void *o; } _interpose_##_old __attribute__((section("__DATA,__interpose"))) = { (const void *)(unsigned long)&_new, (const void *)(unsigned long)&_old };

static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
typedef struct { cl_program p; char *src; char *opts; cl_program cpu; } Prog;
typedef struct { cl_kernel k; cl_program p; char name[128]; size_t nargs; struct { size_t size; unsigned char val[256]; int isMem, isLocal; cl_mem mem; } a[64]; } Kern;
typedef struct { cl_mem m; size_t size; } Mem;
static Prog progs[4096]; static int nprog;
static Kern *kerns; static int nkern;
static Mem mems[65536]; static int nmem;
static cl_device_id cpuDev; static cl_context cpuCtx; static cl_command_queue cpuQ;
static int checked, maxCheck = -1;

static Prog *find_prog(cl_program p) { for (int i = nprog - 1; i >= 0; i--) if (progs[i].p == p) return &progs[i]; return NULL; }
static Kern *find_kern(cl_kernel k) { for (int i = nkern - 1; i >= 0; i--) if (kerns[i].k == k) return &kerns[i]; return NULL; }
static Mem *find_mem(cl_mem m) { for (int i = nmem - 1; i >= 0; i--) if (mems[i].m == m) return &mems[i]; return NULL; }

static cl_program my_clCreateProgramWithSource(cl_context c, cl_uint n, const char **s, const size_t *l, cl_int *e) {
    cl_program p = clCreateProgramWithSource(c, n, s, l, e);
    if (p && nprog < 4096) {
        size_t tot = 0; for (cl_uint i = 0; i < n; i++) tot += l && l[i] ? l[i] : strlen(s[i]);
        char *src = malloc(tot + 1), *w = src;
        for (cl_uint i = 0; i < n; i++) { size_t k = l && l[i] ? l[i] : strlen(s[i]); memcpy(w, s[i], k); w += k; }
        *w = 0;
        if (getenv("CLDIFF_DUMPSRC")) { char fn[512]; snprintf(fn, sizeof fn, "%s/prog%04d.cl", getenv("CLDIFF_DUMPSRC"), nprog); FILE *f = fopen(fn, "w"); if (f) { fputs(src, f); fclose(f); } }
        pthread_mutex_lock(&mu); progs[nprog].p = p; progs[nprog].src = src; progs[nprog].opts = NULL; progs[nprog].cpu = NULL; nprog++; pthread_mutex_unlock(&mu);
    }
    return p;
}
INTERPOSE(my_clCreateProgramWithSource, clCreateProgramWithSource)

static cl_int my_clBuildProgram(cl_program p, cl_uint nd, const cl_device_id *d, const char *o, void (*cb)(cl_program, void *), void *ud) {
    pthread_mutex_lock(&mu); Prog *pr = find_prog(p); if (pr && o) pr->opts = strdup(o); pthread_mutex_unlock(&mu);
    return clBuildProgram(p, nd, d, o, cb, ud);
}
INTERPOSE(my_clBuildProgram, clBuildProgram)

static cl_kernel my_clCreateKernel(cl_program p, const char *name, cl_int *e) {
    cl_kernel k = clCreateKernel(p, name, e);
    if (k) {
        pthread_mutex_lock(&mu);
        if (!kerns) kerns = calloc(65536, sizeof(Kern));
        if (nkern < 65536) { Kern *K = &kerns[nkern++]; memset(K, 0, sizeof *K); K->k = k; K->p = p; snprintf(K->name, sizeof K->name, "%s", name); }
        pthread_mutex_unlock(&mu);
    }
    return k;
}
INTERPOSE(my_clCreateKernel, clCreateKernel)

static cl_mem my_clCreateBuffer(cl_context c, cl_mem_flags f, size_t size, void *host, cl_int *e) {
    cl_mem m = clCreateBuffer(c, f, size, host, e);
    if (m) { pthread_mutex_lock(&mu); if (nmem < 65536) { mems[nmem].m = m; mems[nmem].size = size; nmem++; } pthread_mutex_unlock(&mu); }
    return m;
}
INTERPOSE(my_clCreateBuffer, clCreateBuffer)

static cl_int my_clSetKernelArg(cl_kernel k, cl_uint i, size_t size, const void *v) {
    cl_int e = clSetKernelArg(k, i, size, v);
    pthread_mutex_lock(&mu);
    Kern *K = find_kern(k);
    if (K && i < 64) {
        K->a[i].size = size; K->a[i].isLocal = v == NULL; K->a[i].isMem = 0; K->a[i].mem = NULL;
        if (v && size <= sizeof K->a[i].val) memcpy(K->a[i].val, v, size);
        if (v && size == sizeof(cl_mem)) { cl_mem m = *(const cl_mem *)v; if (m && find_mem(m)) { K->a[i].isMem = 1; K->a[i].mem = m; } }
        if (i + 1 > K->nargs) K->nargs = i + 1;
    }
    pthread_mutex_unlock(&mu);
    return e;
}
INTERPOSE(my_clSetKernelArg, clSetKernelArg)

static int wanted(const char *name) {
    const char *w = getenv("CLDIFF_KERNELS"); if (!w) return 0;
    if (!strcmp(w, "*")) return 1;
    size_t n = strlen(name); const char *p = w;
    while ((p = strstr(p, name))) { if ((p == w || p[-1] == ',') && (p[n] == 0 || p[n] == ',')) return 1; p += n; }
    return 0;
}

static cl_int my_clEnqueueNDRangeKernel(cl_command_queue q, cl_kernel k, cl_uint dim, const size_t *off, const size_t *g, const size_t *l, cl_uint nw, const cl_event *wl, cl_event *ev) {
    if (maxCheck < 0) { const char *m = getenv("CLDIFF_MAX"); maxCheck = m ? atoi(m) : 200; }
    Kern K; Prog *P = NULL; int go = 0;
    pthread_mutex_lock(&mu);
    Kern *kp = find_kern(k);
    if (kp && checked < maxCheck && wanted(kp->name)) {
        static char seenName[512][128]; static int seenCount[512], nseen; int idx = -1, per = getenv("CLDIFF_PER") ? atoi(getenv("CLDIFF_PER")) : 3;
        for (int i = 0; i < nseen; i++) if (!strcmp(seenName[i], kp->name)) idx = i;
        if (idx < 0 && nseen < 512) { idx = nseen++; snprintf(seenName[idx], 128, "%s", kp->name); }
        if (idx >= 0 && seenCount[idx]++ < per) { K = *kp; P = find_prog(kp->p); go = P && P->src; if (go) checked++; }
    }
    pthread_mutex_unlock(&mu);
    if (!go) return clEnqueueNDRangeKernel(q, k, dim, off, g, l, nw, wl, ev);
    // 1. before
    void *before[64] = {0}, *after[64] = {0};
    clFinish(q);
    for (size_t i = 0; i < K.nargs; i++) if (K.a[i].isMem) {
        Mem *M = find_mem(K.a[i].mem); size_t sz = M ? M->size : 0; if (!sz) continue;
        before[i] = malloc(sz); after[i] = malloc(sz);
        clEnqueueReadBuffer(q, K.a[i].mem, CL_TRUE, 0, sz, before[i], 0, NULL, NULL);
    }
    // 2. the real launch
    cl_int e = clEnqueueNDRangeKernel(q, k, dim, off, g, l, nw, wl, ev);
    clFinish(q);
    for (size_t i = 0; i < K.nargs; i++) if (before[i]) { Mem *M = find_mem(K.a[i].mem); clEnqueueReadBuffer(q, K.a[i].mem, CL_TRUE, 0, M->size, after[i], 0, NULL, NULL); }
    // 3. CPU replay
    cl_int ce = 0;
    if (!cpuCtx) {
        cl_platform_id pf; clGetPlatformIDs(1, &pf, NULL); clGetDeviceIDs(pf, CL_DEVICE_TYPE_CPU, 1, &cpuDev, NULL);
        cpuCtx = clCreateContext(NULL, 1, &cpuDev, NULL, NULL, &ce); cpuQ = clCreateCommandQueue(cpuCtx, cpuDev, 0, &ce);
    }
    if (!P->cpu) {
        const char *s = P->src; P->cpu = clCreateProgramWithSource(cpuCtx, 1, &s, NULL, &ce);
        ce = clBuildProgram(P->cpu, 1, &cpuDev, P->opts, NULL, NULL);
        if (ce) { char log[4096] = ""; clGetProgramBuildInfo(P->cpu, cpuDev, CL_PROGRAM_BUILD_LOG, sizeof log, log, NULL); fprintf(stderr, "CLDIFF %s: CPU build failed %d %s\n", K.name, ce, log); }
    }
    cl_kernel ck = clCreateKernel(P->cpu, K.name, &ce);
    cl_mem cm[64] = {0};
    for (size_t i = 0; ck && i < K.nargs; i++) {
        if (K.a[i].isMem && before[i]) { Mem *M = find_mem(K.a[i].mem); cm[i] = clCreateBuffer(cpuCtx, CL_MEM_READ_WRITE | CL_MEM_COPY_HOST_PTR, M->size, before[i], &ce); clSetKernelArg(ck, (cl_uint)i, sizeof(cl_mem), &cm[i]); }
        else if (K.a[i].isLocal) clSetKernelArg(ck, (cl_uint)i, K.a[i].size, NULL);
        else clSetKernelArg(ck, (cl_uint)i, K.a[i].size, K.a[i].val);
    }
    if (ck) {
        ce = clEnqueueNDRangeKernel(cpuQ, ck, dim, off, g, l, 0, NULL, NULL);
        if ((ce == CL_INVALID_WORK_GROUP_SIZE || ce == CL_INVALID_WORK_ITEM_SIZE) && l) ce = clEnqueueNDRangeKernel(cpuQ, ck, dim, off, g, NULL, 0, NULL, NULL);
        clFinish(cpuQ);
    }
    // 4. compare
    char line[2048]; int w = snprintf(line, sizeof line, "CLDIFF #%d %s g=%zu,%zu,%zu l=%zu,%zu,%zu", checked, K.name, g[0], dim > 1 ? g[1] : 1, dim > 2 ? g[2] : 1, l ? l[0] : 0, l && dim > 1 ? l[1] : 0, l && dim > 2 ? l[2] : 0);
    for (size_t i = 0; i < K.nargs; i++) { if (K.a[i].isMem) w += snprintf(line + w, sizeof line - w, " a%zu=mem", i); else if (K.a[i].isLocal) w += snprintf(line + w, sizeof line - w, " a%zu=local%zu", i, K.a[i].size); else if (K.a[i].size == 4) w += snprintf(line + w, sizeof line - w, " a%zu=%d", i, *(int *)K.a[i].val); }
    if (!ck || ce) w += snprintf(line + w, sizeof line - w, " CPU run failed %d", ce);
    for (size_t i = 0; ck && !ce && i < K.nargs; i++) if (before[i]) {
        Mem *M = find_mem(K.a[i].mem); size_t sz = M->size;
        unsigned char *ref = malloc(sz); clEnqueueReadBuffer(cpuQ, cm[i], CL_TRUE, 0, sz, ref, 0, NULL, NULL);
        if (!memcmp(before[i], after[i], sz) && !memcmp(before[i], ref, sz)) { free(ref); continue; }   // untouched
        size_t nf = sz / 4, bad = 0, first = (size_t)-1; double worst = 0;
        const float *a = after[i], *b = ref;
        for (size_t j = 0; j < nf; j++) {
            float x = a[j], y = b[j]; if (x == y || (isnan(x) && isnan(y))) continue;
            double d = fabs((double)x - y), m = fmax(fabs(x), fabs(y)), r = m > 1e-6 ? d / m : d;
            if (r > worst) worst = r;
            if (r > 1e-3) { bad++; if (first == (size_t)-1) first = j; }
        }
        if (bad) w += snprintf(line + w, sizeof line - w, " | arg%zu %zu/%zu off (worst rel %.3g) first[%zu] gpu %.7g cpu %.7g", i, bad, nf, worst, first, a[first], b[first]);
        else w += snprintf(line + w, sizeof line - w, " | arg%zu ok (worst rel %.2g)", i, worst);
        free(ref);
    }
    fprintf(stderr, "%s\n", line);
    for (size_t i = 0; i < K.nargs; i++) { free(before[i]); free(after[i]); if (cm[i]) clReleaseMemObject(cm[i]); }
    if (ck) clReleaseKernel(ck);
    return e;
}
INTERPOSE(my_clEnqueueNDRangeKernel, clEnqueueNDRangeKernel)
