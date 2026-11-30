#define CL_SILENCE_DEPRECATION
#include <OpenCL/opencl.h>
#include <stdio.h>
int main(void) {
  cl_platform_id pf; clGetPlatformIDs(1, &pf, NULL); cl_device_id d[8]; cl_uint n = 0;
  clGetDeviceIDs(pf, CL_DEVICE_TYPE_ALL, 8, d, &n);
  for (cl_uint i = 0; i < n; i++) { char s[256]; cl_device_type t; clGetDeviceInfo(d[i], CL_DEVICE_NAME, sizeof s, s, NULL); clGetDeviceInfo(d[i], CL_DEVICE_TYPE, sizeof t, &t, NULL); printf("%u: %s type %llu\n", i, s, (unsigned long long)t); }
}
