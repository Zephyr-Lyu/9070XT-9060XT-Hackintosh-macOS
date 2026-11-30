// clwait.c: N x (tiny kernel + clFinish), the Geekbench ML pattern. Binary must be named Resolve. usage: Resolve [N] [threads]
#define CL_SILENCE_DEPRECATION
#include <OpenCL/opencl.h>
#include <stdio.h>
#include <stdlib.h>
#include <mach/mach_time.h>
static double now_ms(void) { static mach_timebase_info_data_t tb; if (!tb.denom) mach_timebase_info(&tb); return (double)mach_absolute_time() * tb.numer / tb.denom / 1e6; }
static const char *src = "__kernel void tiny(__global float *a, float k) { size_t i = get_global_id(0); a[i] = a[i] * k + 1.0f; }\n";
int main(int argc, char **argv) {
    int n = argc > 1 ? atoi(argv[1]) : 100000; size_t g = argc > 2 ? (size_t)atol(argv[2]) : 4096;
    cl_platform_id pf; clGetPlatformIDs(1, &pf, NULL); cl_device_id d; clGetDeviceIDs(pf, CL_DEVICE_TYPE_GPU, 1, &d, NULL);
    cl_int e; cl_context c = clCreateContext(NULL, 1, &d, NULL, NULL, &e); cl_command_queue q = clCreateCommandQueue(c, d, 0, &e);
    cl_program p = clCreateProgramWithSource(c, 1, &src, NULL, &e); clBuildProgram(p, 1, &d, NULL, NULL, NULL); cl_kernel k = clCreateKernel(p, "tiny", &e);
    cl_mem a = clCreateBuffer(c, CL_MEM_READ_WRITE, g * 4, NULL, &e); float kk = 1.0001f; clSetKernelArg(k, 0, sizeof a, &a); clSetKernelArg(k, 1, sizeof kk, &kk);
    for (int i = 0; i < 100; i++) { clEnqueueNDRangeKernel(q, k, 1, NULL, &g, NULL, 0, NULL, NULL); clFinish(q); }
    double t0 = now_ms(); for (int i = 0; i < n; i++) { clEnqueueNDRangeKernel(q, k, 1, NULL, &g, NULL, 0, NULL, NULL); clFinish(q); }
    printf("kernel + clFinish: %.1f us each (%d)\n", (now_ms() - t0) * 1000 / n, n);
    return 0;
}
