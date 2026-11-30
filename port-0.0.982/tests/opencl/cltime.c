// cltime.dylib: where an OpenCL application's time goes. Interposes the enqueue calls; each one is followed by clFinish (so the GPU
// time of a kernel is included) and timed. At exit prints per call kind / kernel name: count, total ms, average ms. CLTIME_FROM / CLTIME_TO
// (seconds since start) restrict the accounting to a window (one Geekbench workload). Output on stderr, lines start with "CLTIME".
#define CL_SILENCE_DEPRECATION
#include <OpenCL/opencl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <mach/mach_time.h>
#define INTERPOSE(_new, _old) __attribute__((used)) static struct { const void *n; const void *o; } _interpose_##_old __attribute__((section("__DATA,__interpose"))) = { (const void *)(unsigned long)&_new, (const void *)(unsigned long)&_old };
static double now_ms(void) { static mach_timebase_info_data_t tb; if (!tb.denom) mach_timebase_info(&tb); return (double)mach_absolute_time() * tb.numer / tb.denom / 1e6; }
static double t_start; static double from = 0, to = 1e18;
typedef struct { char name[96]; long n; double ms; } Row;
static Row rows[512]; static int nrows; static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
typedef struct { cl_kernel k; char name[96]; } KN; static KN kn[16384]; static int nkn;
static void add(const char *name, double ms) {
    double t = (now_ms() - t_start) / 1000; if (t < from || t > to) return;
    pthread_mutex_lock(&mu); int i = 0; for (; i < nrows; i++) if (!strcmp(rows[i].name, name)) break;
    if (i == nrows && nrows < 512) { snprintf(rows[nrows].name, 96, "%s", name); nrows++; }
    if (i < 512) { rows[i].n++; rows[i].ms += ms; } pthread_mutex_unlock(&mu);
}
static int cmp(const void *a, const void *b) { double x = ((const Row *)a)->ms, y = ((const Row *)b)->ms; return x < y ? 1 : x > y ? -1 : 0; }
__attribute__((destructor)) static void dump(void) {
    qsort(rows, nrows, sizeof rows[0], cmp); double tot = 0; for (int i = 0; i < nrows; i++) tot += rows[i].ms;
    fprintf(stderr, "CLTIME total %.1f ms in OpenCL calls (window %.0f-%.0f s)\n", tot, from, to > 1e17 ? -1.0 : to);
    for (int i = 0; i < nrows && i < 40; i++) fprintf(stderr, "CLTIME %-40s %7ld calls %9.1f ms %8.3f ms avg\n", rows[i].name, rows[i].n, rows[i].ms, rows[i].ms / rows[i].n);
}
__attribute__((constructor)) static void init(void) { t_start = now_ms(); if (getenv("CLTIME_FROM")) from = atof(getenv("CLTIME_FROM")); if (getenv("CLTIME_TO")) to = atof(getenv("CLTIME_TO")); }

static cl_kernel my_clCreateKernel(cl_program p, const char *name, cl_int *e) {
    cl_kernel k = clCreateKernel(p, name, e);
    if (k) { pthread_mutex_lock(&mu); if (nkn < 16384) { kn[nkn].k = k; snprintf(kn[nkn].name, 96, "K %s", name); nkn++; } pthread_mutex_unlock(&mu); }
    return k;
}
INTERPOSE(my_clCreateKernel, clCreateKernel)
static const char *kname(cl_kernel k) { for (int i = nkn - 1; i >= 0; i--) if (kn[i].k == k) return kn[i].name; return "K ?"; }

#define TIMED(label, call) do { clFinish(q); double t0_ = now_ms(); cl_int r_ = call; clFinish(q); add(label, now_ms() - t0_); return r_; } while (0)
static cl_int my_clEnqueueNDRangeKernel(cl_command_queue q, cl_kernel k, cl_uint dim, const size_t *off, const size_t *g, const size_t *l, cl_uint nw, const cl_event *wl, cl_event *ev) {
    TIMED(kname(k), clEnqueueNDRangeKernel(q, k, dim, off, g, l, nw, wl, ev));
}
INTERPOSE(my_clEnqueueNDRangeKernel, clEnqueueNDRangeKernel)
static cl_int my_clEnqueueReadBuffer(cl_command_queue q, cl_mem m, cl_bool b, size_t o, size_t s, void *p, cl_uint nw, const cl_event *wl, cl_event *ev) { TIMED("readBuffer", clEnqueueReadBuffer(q, m, b, o, s, p, nw, wl, ev)); }
INTERPOSE(my_clEnqueueReadBuffer, clEnqueueReadBuffer)
static cl_int my_clEnqueueWriteBuffer(cl_command_queue q, cl_mem m, cl_bool b, size_t o, size_t s, const void *p, cl_uint nw, const cl_event *wl, cl_event *ev) { TIMED("writeBuffer", clEnqueueWriteBuffer(q, m, b, o, s, p, nw, wl, ev)); }
INTERPOSE(my_clEnqueueWriteBuffer, clEnqueueWriteBuffer)
static cl_int my_clEnqueueReadImage(cl_command_queue q, cl_mem m, cl_bool b, const size_t *o, const size_t *r, size_t rp, size_t sp, void *p, cl_uint nw, const cl_event *wl, cl_event *ev) { TIMED("readImage", clEnqueueReadImage(q, m, b, o, r, rp, sp, p, nw, wl, ev)); }
INTERPOSE(my_clEnqueueReadImage, clEnqueueReadImage)
static cl_int my_clEnqueueWriteImage(cl_command_queue q, cl_mem m, cl_bool b, const size_t *o, const size_t *r, size_t rp, size_t sp, const void *p, cl_uint nw, const cl_event *wl, cl_event *ev) { TIMED("writeImage", clEnqueueWriteImage(q, m, b, o, r, rp, sp, p, nw, wl, ev)); }
INTERPOSE(my_clEnqueueWriteImage, clEnqueueWriteImage)
static void *my_clEnqueueMapBuffer(cl_command_queue q, cl_mem m, cl_bool b, cl_map_flags f, size_t o, size_t s, cl_uint nw, const cl_event *wl, cl_event *ev, cl_int *e) {
    clFinish(q); double t0 = now_ms(); void *r = clEnqueueMapBuffer(q, m, b, f, o, s, nw, wl, ev, e); clFinish(q); add("mapBuffer", now_ms() - t0); return r;
}
INTERPOSE(my_clEnqueueMapBuffer, clEnqueueMapBuffer)
static void *my_clEnqueueMapImage(cl_command_queue q, cl_mem m, cl_bool b, cl_map_flags f, const size_t *o, const size_t *r, size_t *rp, size_t *sp, cl_uint nw, const cl_event *wl, cl_event *ev, cl_int *e) {
    clFinish(q); double t0 = now_ms(); void *x = clEnqueueMapImage(q, m, b, f, o, r, rp, sp, nw, wl, ev, e); clFinish(q); add("mapImage", now_ms() - t0); return x;
}
INTERPOSE(my_clEnqueueMapImage, clEnqueueMapImage)
static cl_int my_clEnqueueUnmapMemObject(cl_command_queue q, cl_mem m, void *p, cl_uint nw, const cl_event *wl, cl_event *ev) { TIMED("unmap", clEnqueueUnmapMemObject(q, m, p, nw, wl, ev)); }
INTERPOSE(my_clEnqueueUnmapMemObject, clEnqueueUnmapMemObject)
