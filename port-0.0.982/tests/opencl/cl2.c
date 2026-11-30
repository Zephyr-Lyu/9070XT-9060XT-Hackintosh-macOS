// Builds kernels with every OpenCL argument kind, so their AIR metadata can be read (the hook saves the bitcode).
#define CL_SILENCE_DEPRECATION
#include <OpenCL/opencl.h>
#include <stdio.h>
#include <string.h>
static const char *src =
"typedef struct { float x; int y; float4 z; } S;\n"
"__kernel void k_local(__global float *o, __local float *tmp, int n) { tmp[get_local_id(0)] = n; barrier(CLK_LOCAL_MEM_FENCE); o[get_global_id(0)] = tmp[0]; }\n"
"__kernel void k_image(__read_only image2d_t src, __write_only image2d_t dst, sampler_t s) { int2 p = (int2)(get_global_id(0), get_global_id(1)); write_imagef(dst, p, read_imagef(src, s, p)); }\n"
"__kernel void k_struct(__global float *o, S s, int4 v, __constant float *c) { o[get_global_id(0)] = s.x + s.y + s.z.w + v.x + c[0]; }\n"
"__kernel void k_img3(__read_only image3d_t a, __global float4 *o) { o[0] = read_imagef(a, (int4)(0,0,0,0)); }\n";
int main(int argc, char **argv) {
  cl_platform_id pf; clGetPlatformIDs(1, &pf, NULL); cl_device_id d; clGetDeviceIDs(pf, CL_DEVICE_TYPE_GPU, 1, &d, NULL);
  cl_int e; cl_context ctx = clCreateContext(NULL, 1, &d, NULL, NULL, &e);
  cl_program p = clCreateProgramWithSource(ctx, 1, &src, NULL, &e); e = clBuildProgram(p, 1, &d, NULL, NULL, NULL); printf("build %d\n", e);
  if (e) { char log[8192]; clGetProgramBuildInfo(p, d, CL_PROGRAM_BUILD_LOG, sizeof log, log, NULL); printf("%s\n", log); }
  const char *names[] = { "k_local", "k_image", "k_struct", "k_img3" };
  for (int i = 0; i < 4; i++) { if (argc > 1 && strcmp(argv[1], names[i])) continue; cl_kernel k = clCreateKernel(p, names[i], &e); printf("%s %d\n", names[i], e); fflush(stdout); }
  return 0;
}
