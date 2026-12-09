// clrw.c: clEnqueueWriteBuffer / clEnqueueReadBuffer cost by size and host pointer alignment.
#define CL_SILENCE_DEPRECATION
#include <OpenCL/opencl.h>
#include <stdio.h>
#include <stdlib.h>
#include <mach/mach_time.h>
static double now_ms(void) { static mach_timebase_info_data_t tb; if (!tb.denom) mach_timebase_info(&tb); return (double)mach_absolute_time() * tb.numer / tb.denom / 1e6; }
int main(void) {
    cl_platform_id pf; clGetPlatformIDs(1, &pf, NULL); cl_device_id d; clGetDeviceIDs(pf, CL_DEVICE_TYPE_GPU, 1, &d, NULL);
    cl_int e; cl_context c = clCreateContext(NULL, 1, &d, NULL, NULL, &e); cl_command_queue q = clCreateCommandQueue(c, d, 0, &e);
    size_t sizes[4] = { 1 << 20, 8 << 20, 32 << 20, 128 << 20 };
    for (int s = 0; s < 4; s++) {
        size_t n = sizes[s]; cl_mem m = clCreateBuffer(c, CL_MEM_READ_WRITE, n, NULL, &e);
        char *al; posix_memalign((void **)&al, 16384, n + 16384); char *un = al + 64;
        for (int a = 0; a < 2; a++) {
            char *h = a ? un : al;
            clEnqueueWriteBuffer(q, m, CL_TRUE, 0, n, h, 0, NULL, NULL);
            int it = n >= (32u << 20) ? 4 : 16;
            double t0 = now_ms(); for (int i = 0; i < it; i++) clEnqueueWriteBuffer(q, m, CL_TRUE, 0, n, h, 0, NULL, NULL); double t1 = now_ms();
            for (int i = 0; i < it; i++) clEnqueueReadBuffer(q, m, CL_TRUE, 0, n, h, 0, NULL, NULL); double t2 = now_ms();
            printf("%4zu MiB %-9s write %7.2f ms (%5.1f GB/s)  read %7.2f ms (%5.1f GB/s)\n", n >> 20, a ? "unaligned" : "aligned", (t1 - t0) / it, n / 1e6 / (t1 - t0) * it, (t2 - t1) / it, n / 1e6 / (t2 - t1) * it);
        }
        clReleaseMemObject(m); free(al);
    }
    return 0;
}
