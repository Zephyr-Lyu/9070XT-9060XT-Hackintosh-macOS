// smx.c: one OpenCL program source given on the command line (a locally dumped one; not in this repo) run alone: activation_softmax with a 774144 x 32 launch, stride 21, 128 B local.
#define CL_SILENCE_DEPRECATION
#include <OpenCL/opencl.h>
#include <stdio.h>
#include <stdlib.h>
#include <mach/mach_time.h>
static double now_ms(void) { static mach_timebase_info_data_t tb; if (!tb.denom) mach_timebase_info(&tb); return (double)mach_absolute_time() * tb.numer / tb.denom / 1e6; }
int main(int argc, char **argv) {
    FILE *f = fopen(argc > 1 ? argv[1] : "../clsrc/prog0011.cl", "rb"); fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET); char *src = calloc(1, n + 1); fread(src, 1, n, f); fclose(f);
    const char *kname = argc > 2 ? argv[2] : "activation_softmax";
    cl_platform_id pf; clGetPlatformIDs(1, &pf, NULL); cl_device_id d; clGetDeviceIDs(pf, CL_DEVICE_TYPE_GPU, 1, &d, NULL);
    cl_int e; cl_context c = clCreateContext(NULL, 1, &d, NULL, NULL, &e); cl_command_queue q = clCreateCommandQueue(c, d, 0, &e);
    cl_program p = clCreateProgramWithSource(c, 1, (const char **)&src, NULL, &e); e = clBuildProgram(p, 1, &d, NULL, NULL, NULL); if (e) { printf("build %d\n", e); return 1; }
    cl_kernel k = clCreateKernel(p, kname, &e); if (e) { printf("kernel %d\n", e); return 1; }
    int elements = 774144, stride = 21; size_t g = 774144, l = 32;
    float *h = malloc(elements * 4); for (int i = 0; i < elements; i++) h[i] = (float)(i % 97) * 0.01f;
    cl_mem in = clCreateBuffer(c, CL_MEM_READ_WRITE | CL_MEM_COPY_HOST_PTR, elements * 4, h, &e), out = clCreateBuffer(c, CL_MEM_READ_WRITE, elements * 4, NULL, &e);
    clSetKernelArg(k, 0, sizeof in, &in); clSetKernelArg(k, 1, sizeof out, &out); clSetKernelArg(k, 2, 4, &elements); clSetKernelArg(k, 3, 4, &stride); clSetKernelArg(k, 4, 128, NULL);
    clEnqueueNDRangeKernel(q, k, 1, NULL, &g, &l, 0, NULL, NULL); clFinish(q);
    double t0 = now_ms(); for (int i = 0; i < 20; i++) clEnqueueNDRangeKernel(q, k, 1, NULL, &g, &l, 0, NULL, NULL); clFinish(q); double t1 = now_ms();
    printf("%s: %.3f ms per launch\n", kname, (t1 - t0) / 20);
    return 0;
}
