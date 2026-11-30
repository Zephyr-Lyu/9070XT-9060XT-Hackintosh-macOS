#define CL_SILENCE_DEPRECATION
#include <OpenCL/opencl.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
static const char *src = "__kernel void tiny(__global float *a, float k) { size_t i = get_global_id(0); a[i] = a[i] * k + 1.0f; }\n";
int main(void) {
    cl_platform_id pf; clGetPlatformIDs(1, &pf, NULL); cl_device_id d; clGetDeviceIDs(pf, CL_DEVICE_TYPE_GPU, 1, &d, NULL);
    cl_int e; cl_context c = clCreateContext(NULL, 1, &d, NULL, NULL, &e); cl_command_queue q = clCreateCommandQueue(c, d, 0, &e);
    cl_program p = clCreateProgramWithSource(c, 1, &src, NULL, &e); clBuildProgram(p, 1, &d, NULL, NULL, NULL);
    cl_kernel k = clCreateKernel(p, "tiny", &e); size_t n = 1 << 20; float *h = calloc(n, 4);
    cl_mem a = clCreateBuffer(c, CL_MEM_READ_WRITE, n * 4, NULL, &e);
    float kk = 2; clSetKernelArg(k, 0, sizeof a, &a); clSetKernelArg(k, 1, sizeof kk, &kk);
    fprintf(stderr, "MARK write\n"); write(2, "", 0);
    clEnqueueWriteBuffer(q, a, CL_TRUE, 0, n * 4, h, 0, NULL, NULL);
    fprintf(stderr, "MARK kernel\n");
    clEnqueueNDRangeKernel(q, k, 1, NULL, &n, NULL, 0, NULL, NULL); clFinish(q);
    fprintf(stderr, "MARK read\n");
    clEnqueueReadBuffer(q, a, CL_TRUE, 0, n * 4, h, 0, NULL, NULL);
    fprintf(stderr, "MARK done %g\n", h[5]);
    return 0;
}
