/* roadmap-4k160 868 (S3a): what the display model (vendor/, AMD DML 2.1, MIT) needs from its environment.
 * ONE file for both builds: the kernel extension (KERNEL defined: no libc, asserts are no-ops, no console) and the host tests (libc, real asserts).
 * The model itself is compiled unchanged in both (vendor/src; dml2_core_dcn4_calcs.c carries the absent-chroma guards of the reference build). */
#ifndef N48_DML_OS_TYPES_H
#define N48_DML_OS_TYPES_H
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <string.h>
#ifdef KERNEL
#include "lim.h"
#ifndef UINT_MAX
#define UINT_MAX 0xffffffffu
#endif
#ifndef INT_MAX
#define INT_MAX 0x7fffffff
#endif
#define ASSERT(x) ((void)0)
#define ASSERT_CRITICAL(x) ((void)0)
#define dm_output_to_console(...) ((void)0)
#else
#include <stdlib.h>
#include <stdio.h>
#include <assert.h>
#include <limits.h>
#define ASSERT(x) assert(x)
#define ASSERT_CRITICAL(x) assert(x)
#define dm_output_to_console(...) fprintf(stderr, __VA_ARGS__)
#endif
#define dc_assert_fp_enabled() ((void)0)
#define ARRAY_SIZE(x) (sizeof(x)/sizeof((x)[0]))
#define noinline_for_stack __attribute__((noinline))
#define swap(a,b) do { __typeof__(a) n48_swap_value=(a); (a)=(b); (b)=n48_swap_value; } while (0)
#endif
