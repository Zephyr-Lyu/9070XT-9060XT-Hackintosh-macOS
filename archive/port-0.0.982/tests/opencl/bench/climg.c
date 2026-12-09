// climg.c: OpenCL image bandwidth: 4096x4096 RGBA8 and RGBA32F image -> image copy kernels.
#define CL_SILENCE_DEPRECATION
#include <OpenCL/opencl.h>
#include <stdio.h>
#include <stdlib.h>
#include <mach/mach_time.h>
static double now_ms(void) { static mach_timebase_info_data_t tb; if (!tb.denom) mach_timebase_info(&tb); return (double)mach_absolute_time() * tb.numer / tb.denom / 1e6; }
static const char *src =
"__kernel void cp(__read_only image2d_t a, __write_only image2d_t b) { int2 p = (int2)(get_global_id(0), get_global_id(1)); write_imagef(b, p, read_imagef(a, p) * 0.5f); }\n"
"__constant sampler_t s = CLK_NORMALIZED_COORDS_TRUE | CLK_ADDRESS_CLAMP_TO_EDGE | CLK_FILTER_LINEAR;\n"
"__kernel void smp(__read_only image2d_t a, __write_only image2d_t b) { int2 p = (int2)(get_global_id(0), get_global_id(1)); float2 c = ((float2)(p.x, p.y) + 0.5f) / (float2)(get_image_width(a), get_image_height(a)); write_imagef(b, p, read_imagef(a, s, c)); }\n";
int main(void) {
    cl_platform_id pf; clGetPlatformIDs(1, &pf, NULL); cl_device_id d; clGetDeviceIDs(pf, CL_DEVICE_TYPE_GPU, 1, &d, NULL);
    cl_int e; cl_context c = clCreateContext(NULL, 1, &d, NULL, NULL, &e); cl_command_queue q = clCreateCommandQueue(c, d, 0, &e);
    cl_program p = clCreateProgramWithSource(c, 1, &src, NULL, &e); clBuildProgram(p, 1, &d, NULL, NULL, NULL);
    const char *kn[2] = { "cp", "smp" };
    cl_channel_type ct[2] = { CL_UNORM_INT8, CL_FLOAT }; const char *cn[2] = { "RGBA8", "RGBA32F" }; int bpp[2] = { 4, 16 };
    size_t W = 4096, H = 4096, g[2] = { W, H };
    for (int f = 0; f < 2; f++) {
        cl_image_format fmt = { CL_RGBA, ct[f] };
        cl_mem A = clCreateImage2D(c, CL_MEM_READ_WRITE, &fmt, W, H, 0, NULL, &e), B = clCreateImage2D(c, CL_MEM_READ_WRITE, &fmt, W, H, 0, NULL, &e);
        for (int k = 0; k < 2; k++) {
            cl_kernel kk = clCreateKernel(p, kn[k], &e); clSetKernelArg(kk, 0, sizeof A, &A); clSetKernelArg(kk, 1, sizeof B, &B);
            clEnqueueNDRangeKernel(q, kk, 2, NULL, g, NULL, 0, NULL, NULL); clFinish(q);
            double t0 = now_ms(); for (int i = 0; i < 10; i++) clEnqueueNDRangeKernel(q, kk, 2, NULL, g, NULL, 0, NULL, NULL); clFinish(q); double t1 = now_ms();
            double mb = 2.0 * W * H * bpp[f] / 1048576.0;
            printf("%s %-3s %.3f ms each = %.1f GB/s\n", cn[f], kn[k], (t1 - t0) / 10, mb / 1024 / ((t1 - t0) / 10 / 1000));
        }
        void *h = malloc(W * H * bpp[f]); size_t o[3] = { 0, 0, 0 }, r[3] = { W, H, 1 };
        double t0 = now_ms(); clEnqueueWriteImage(q, A, CL_TRUE, o, r, 0, 0, h, 0, NULL, NULL); double t1 = now_ms(); clEnqueueReadImage(q, B, CL_TRUE, o, r, 0, 0, h, 0, NULL, NULL); double t2 = now_ms();
        printf("%s write image %.2f ms, read image %.2f ms (%.0f MiB)\n", cn[f], t1 - t0, t2 - t1, W * H * bpp[f] / 1048576.0);
    }
    return 0;
}
