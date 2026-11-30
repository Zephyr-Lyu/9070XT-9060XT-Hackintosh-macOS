#ifndef N48_M4GEOMETRY100_H
#define N48_M4GEOMETRY100_H
/* Row-major Vulkan word i -> source word in packed Metal float4x3. */
#define N48M100_MATRIX_WORD(i,row) ((row)?(i):((i)%4)*3+(i)/4)
#endif
