// clbig.c: a 600 MiB OpenCL buffer (larger than one 256 MiB import): write, kernel (copy-to-cube pattern), read back, check; kernel bandwidth.
#define CL_SILENCE_DEPRECATION
#include <OpenCL/opencl.h>
#include <stdio.h>
#include <stdlib.h>
#include <mach/mach_time.h>
static double now_ms(void) { static mach_timebase_info_data_t tb; if (!tb.denom) mach_timebase_info(&tb); return (double)mach_absolute_time() * tb.numer / tb.denom / 1e6; }
static const char *src = "__kernel void cp(__global const float *s, __global float *d, int layer, int n) { int i = get_global_id(0); if (i < n) d[layer * n + i] = s[i] * 2.0f + (float)layer; }\n";
int main(void) {
    cl_platform_id pf; clGetPlatformIDs(1, &pf, NULL); cl_device_id dv; clGetDeviceIDs(pf, CL_DEVICE_TYPE_GPU, 1, &dv, NULL);
    cl_int e; cl_context c = clCreateContext(NULL, 1, &dv, NULL, NULL, &e); cl_command_queue q = clCreateCommandQueue(c, dv, 0, &e);
    cl_program p = clCreateProgramWithSource(c, 1, &src, NULL, &e); clBuildProgram(p, 1, &dv, NULL, NULL, NULL); cl_kernel k = clCreateKernel(p, "cp", &e);
    int n = 6 << 20, layers = 25; size_t big = (size_t)n * layers * 4;   // 600 MiB
    float *h = malloc((size_t)n * 4); for (int i = 0; i < n; i++) h[i] = (float)(i % 1000);
    cl_mem S = clCreateBuffer(c, CL_MEM_READ_ONLY | CL_MEM_COPY_HOST_PTR, (size_t)n * 4, h, &e), D = clCreateBuffer(c, CL_MEM_READ_WRITE, big, NULL, &e);
    printf("buffers: %d %d (dst %zu MiB)\n", e, 0, big >> 20);
    size_t g = n; clSetKernelArg(k, 0, sizeof S, &S); clSetKernelArg(k, 1, sizeof D, &D); clSetKernelArg(k, 3, 4, &n);
    for (int l = 0; l < layers; l++) { clSetKernelArg(k, 2, 4, &l); clEnqueueNDRangeKernel(q, k, 1, NULL, &g, NULL, 0, NULL, NULL); } clFinish(q);
    double t0 = now_ms(); for (int r = 0; r < 4; r++) for (int l = 0; l < layers; l++) { clSetKernelArg(k, 2, 4, &l); clEnqueueNDRangeKernel(q, k, 1, NULL, &g, NULL, 0, NULL, NULL); } clFinish(q); double t1 = now_ms();
    printf("copy kernel into the 600 MiB buffer: %.3f ms per layer = %.1f GB/s\n", (t1 - t0) / (4 * layers), (double)n * 8 / 1e6 / ((t1 - t0) / (4 * layers)));
    float *back = malloc(big); clEnqueueReadBuffer(q, D, CL_TRUE, 0, big, back, 0, NULL, NULL);
    long bad = 0; for (int l = 0; l < layers; l++) for (int i = 0; i < n; i += 997) if (back[(size_t)l * n + i] != h[i] * 2.0f + l) bad++;
    printf("%s: %ld bad samples (layers 0..%d, last piece included)\n", bad ? "FAIL" : "PASS", bad, layers - 1);
    return bad != 0;
}
