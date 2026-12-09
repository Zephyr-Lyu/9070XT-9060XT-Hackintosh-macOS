#define CL_SILENCE_DEPRECATION
#include <OpenCL/opencl.h>
#include <stdio.h>
#include <stdlib.h>
static const char *src = "__kernel void w(__global float *a) { a[get_global_id(0)] = 1.0f; }\n";
int main(void) {
    cl_platform_id pf; clGetPlatformIDs(1, &pf, NULL); cl_device_id d; clGetDeviceIDs(pf, CL_DEVICE_TYPE_GPU, 1, &d, NULL);
    cl_int e; cl_context c = clCreateContext(NULL, 1, &d, NULL, NULL, &e); cl_command_queue q = clCreateCommandQueue(c, d, 0, &e);
    cl_program p = clCreateProgramWithSource(c, 1, &src, NULL, &e); clBuildProgram(p, 1, &d, NULL, NULL, NULL); cl_kernel k = clCreateKernel(p, "w", &e);
    cl_mem_flags fl[4] = { 0, CL_MEM_READ_WRITE, CL_MEM_READ_ONLY, CL_MEM_WRITE_ONLY }; size_t n = 2 << 20; float *h = calloc(n, 4);
    for (int i = 0; i < 4; i++) for (int first = 0; first < 2; first++) {
        fprintf(stderr, "MARK flags 0x%llx first=%s\n", (unsigned long long)fl[i], first ? "write" : "kernel");
        cl_mem m = clCreateBuffer(c, fl[i], n * 4, NULL, &e);
        if (first) clEnqueueWriteBuffer(q, m, CL_TRUE, 0, n * 4, h, 0, NULL, NULL);
        clSetKernelArg(k, 0, sizeof m, &m); clEnqueueNDRangeKernel(q, k, 1, NULL, &n, NULL, 0, NULL, NULL); clFinish(q); clReleaseMemObject(m);
    }
    return 0;
}
