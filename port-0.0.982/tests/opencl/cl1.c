// Minimal OpenCL test: one kernel with N arguments, run it, check the result.
#define CL_SILENCE_DEPRECATION
#include <OpenCL/opencl.h>
#include <stdio.h>
#include <stdlib.h>
static const char *src =
"__kernel void add(__global const float *a, __global const float *b, __global float *c, const float k) {\n"
"  size_t i = get_global_id(0); c[i] = a[i] + b[i] * k; }\n";
int main(void) {
  cl_platform_id pf; cl_uint np = 0; cl_int e = clGetPlatformIDs(1, &pf, &np); printf("platforms %u e=%d\n", np, e);
  cl_device_id dev[4]; cl_uint nd = 0; e = clGetDeviceIDs(pf, CL_DEVICE_TYPE_GPU, 4, dev, &nd); printf("gpu devices %u e=%d\n", nd, e);
  if (!nd) return 1;
  char name[256]; clGetDeviceInfo(dev[0], CL_DEVICE_NAME, sizeof name, name, NULL); printf("device %s\n", name);
  cl_context ctx = clCreateContext(NULL, 1, dev, NULL, NULL, &e); printf("context e=%d\n", e);
  cl_command_queue q = clCreateCommandQueue(ctx, dev[0], 0, &e); printf("queue e=%d\n", e);
  cl_program p = clCreateProgramWithSource(ctx, 1, &src, NULL, &e); printf("program e=%d\n", e); fflush(stdout);
  e = clBuildProgram(p, 1, dev, NULL, NULL, NULL); printf("build e=%d\n", e); fflush(stdout);
  if (e) { char log[8192]; clGetProgramBuildInfo(p, dev[0], CL_PROGRAM_BUILD_LOG, sizeof log, log, NULL); printf("%s\n", log); }
  cl_kernel k = clCreateKernel(p, "add", &e); printf("kernel e=%d\n", e); fflush(stdout);
  enum { N = 1024 }; float a[N], b[N], c[N]; for (int i = 0; i < N; i++) { a[i] = i; b[i] = 2; c[i] = -1; }
  cl_mem A = clCreateBuffer(ctx, CL_MEM_READ_ONLY | CL_MEM_COPY_HOST_PTR, sizeof a, a, &e);
  cl_mem B = clCreateBuffer(ctx, CL_MEM_READ_ONLY | CL_MEM_COPY_HOST_PTR, sizeof b, b, &e);
  cl_mem C = clCreateBuffer(ctx, CL_MEM_WRITE_ONLY, sizeof c, NULL, &e);
  float kk = 3; cl_uint na = 0; clGetKernelInfo(k, CL_KERNEL_NUM_ARGS, sizeof na, &na, NULL); printf("num args %u\n", na);
  printf("set %d %d %d %d\n", clSetKernelArg(k, 0, sizeof A, &A), clSetKernelArg(k, 1, sizeof B, &B), clSetKernelArg(k, 2, sizeof C, &C), clSetKernelArg(k, 3, sizeof kk, &kk));
  size_t g = N; e = clEnqueueNDRangeKernel(q, k, 1, NULL, &g, NULL, 0, NULL, NULL); printf("enqueue e=%d\n", e);
  e = clEnqueueReadBuffer(q, C, CL_TRUE, 0, sizeof c, c, 0, NULL, NULL); printf("read e=%d\n", e);
  int bad = 0; for (int i = 0; i < N; i++) if (c[i] != a[i] + 6) bad++;
  printf("%s bad=%d c[5]=%g\n", bad ? "FAIL" : "PASS", bad, c[5]);
  return bad != 0;
}
