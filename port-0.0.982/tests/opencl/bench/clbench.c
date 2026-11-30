// clbench.c: OpenCL launch cost on the GPU. Measures (a) N back-to-back launches of a tiny kernel then one clFinish,
// (b) launch + clFinish each time, (c) one big launch (bandwidth), (d) write/read buffer round trips. Binary must be named Resolve.
#define CL_SILENCE_DEPRECATION
#include <OpenCL/opencl.h>
#include <stdio.h>
#include <stdlib.h>
#include <mach/mach_time.h>
static double now_ms(void) { static mach_timebase_info_data_t tb; if (!tb.denom) mach_timebase_info(&tb); return (double)mach_absolute_time() * tb.numer / tb.denom / 1e6; }
static const char *src =
"__kernel void tiny(__global float *a, float k) { size_t i = get_global_id(0); a[i] = a[i] * k + 1.0f; }\n"
"__kernel void big(__global const float4 *a, __global float4 *b) { size_t i = get_global_id(0); b[i] = a[i] * 2.0f + 1.0f; }\n";
int main(int argc, char **argv) {
    int n = argc > 1 ? atoi(argv[1]) : 1000;
    cl_platform_id pf; clGetPlatformIDs(1, &pf, NULL); cl_device_id d; clGetDeviceIDs(pf, CL_DEVICE_TYPE_GPU, 1, &d, NULL);
    cl_int e; cl_context c = clCreateContext(NULL, 1, &d, NULL, NULL, &e); cl_command_queue q = clCreateCommandQueue(c, d, 0, &e);
    cl_program p = clCreateProgramWithSource(c, 1, &src, NULL, &e); clBuildProgram(p, 1, &d, NULL, NULL, NULL);
    cl_kernel kt = clCreateKernel(p, "tiny", &e), kb = clCreateKernel(p, "big", &e);
    size_t small = 4096, bigN = 16 << 20;   // 16 M float4 = 256 MiB
    cl_mem a = clCreateBuffer(c, CL_MEM_READ_WRITE, small * 4, NULL, &e);
    cl_mem A = clCreateBuffer(c, CL_MEM_READ_WRITE, bigN * 16, NULL, &e), B = clCreateBuffer(c, CL_MEM_READ_WRITE, bigN * 16, NULL, &e);
    float k = 1.0001f; clSetKernelArg(kt, 0, sizeof a, &a); clSetKernelArg(kt, 1, sizeof k, &k);
    clSetKernelArg(kb, 0, sizeof A, &A); clSetKernelArg(kb, 1, sizeof B, &B);
    clEnqueueNDRangeKernel(q, kt, 1, NULL, &small, NULL, 0, NULL, NULL); clFinish(q);   // warm
    double t0 = now_ms(); for (int i = 0; i < n; i++) clEnqueueNDRangeKernel(q, kt, 1, NULL, &small, NULL, 0, NULL, NULL);
    double t1 = now_ms(); clFinish(q); double t2 = now_ms();
    printf("A %d launches back to back: enqueue %.3f ms each, total incl. finish %.3f ms each\n", n, (t1 - t0) / n, (t2 - t0) / n);
    t0 = now_ms(); for (int i = 0; i < n / 10; i++) { clEnqueueNDRangeKernel(q, kt, 1, NULL, &small, NULL, 0, NULL, NULL); clFinish(q); }
    t1 = now_ms(); printf("B launch+finish: %.3f ms each\n", (t1 - t0) / (n / 10));
    clEnqueueNDRangeKernel(q, kb, 1, NULL, &bigN, NULL, 0, NULL, NULL); clFinish(q);
    t0 = now_ms(); for (int i = 0; i < 10; i++) clEnqueueNDRangeKernel(q, kb, 1, NULL, &bigN, NULL, 0, NULL, NULL); clFinish(q); t1 = now_ms();
    printf("C big kernel (512 MiB moved): %.3f ms each = %.1f GB/s\n", (t1 - t0) / 10, 512.0 / 1024 / ((t1 - t0) / 10 / 1000));
    float *h = malloc(small * 4);
    t0 = now_ms(); for (int i = 0; i < n / 10; i++) { clEnqueueWriteBuffer(q, a, CL_TRUE, 0, small * 4, h, 0, NULL, NULL); clEnqueueReadBuffer(q, a, CL_TRUE, 0, small * 4, h, 0, NULL, NULL); }
    t1 = now_ms(); printf("D 16 KiB write+read blocking: %.3f ms per pair\n", (t1 - t0) / (n / 10));
    return 0;
}
