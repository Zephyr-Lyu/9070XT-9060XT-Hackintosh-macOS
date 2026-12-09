// clflags.dylib: histogram of clCreateBuffer flags / sizes (stderr at exit, lines "CLFLAGS").
#define CL_SILENCE_DEPRECATION
#include <OpenCL/opencl.h>
#include <stdio.h>
#define INTERPOSE(_new, _old) __attribute__((used)) static struct { const void *n; const void *o; } _interpose_##_old __attribute__((section("__DATA,__interpose"))) = { (const void *)(unsigned long)&_new, (const void *)(unsigned long)&_old };
static struct { cl_mem_flags f; long n; size_t bytes; } h[64]; static int nh;
static cl_mem my_clCreateBuffer(cl_context c, cl_mem_flags f, size_t size, void *host, cl_int *e) {
    int i = 0; for (; i < nh; i++) if (h[i].f == f) break; if (i == nh && nh < 64) { h[nh].f = f; nh++; } if (i < 64) { h[i].n++; h[i].bytes += size; }
    return clCreateBuffer(c, f, size, host, e);
}
INTERPOSE(my_clCreateBuffer, clCreateBuffer)
__attribute__((destructor)) static void dump(void) { for (int i = 0; i < nh; i++) fprintf(stderr, "CLFLAGS flags 0x%llx: %ld buffers, %zu MiB\n", (unsigned long long)h[i].f, h[i].n, h[i].bytes >> 20); }
