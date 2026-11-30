// Single-thread copy bandwidth, 256 MiB blocks: libc memmove, rep movsb, AVX2 streaming stores.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <immintrin.h>
#include <mach/mach_time.h>
static double now_ms(void) { static mach_timebase_info_data_t tb; if (!tb.denom) mach_timebase_info(&tb); return (double)mach_absolute_time() * tb.numer / tb.denom / 1e6; }
static void movsb(void *d, const void *s, size_t n) { __asm__ volatile("rep movsb" : "+D"(d), "+S"(s), "+c"(n) : : "memory"); }
__attribute__((target("avx2"))) static void nt(void *d, const void *s, size_t n) { for (size_t i = 0; i < n; i += 32) _mm256_stream_si256((__m256i *)((char *)d + i), _mm256_load_si256((const __m256i *)((const char *)s + i))); _mm_sfence(); }
int main(void) { size_t n = 256u << 20; void *a = aligned_alloc(4096, n), *b = aligned_alloc(4096, n); memset(a, 1, n); memset(b, 2, n);
  const char *nm[3] = { "libc memmove", "rep movsb", "AVX2 streaming" };
  for (int m = 0; m < 3; m++) { double best = 1e9; for (int r = 0; r < 5; r++) { double t = now_ms(); if (m == 0) memmove(b, a, n); else if (m == 1) movsb(b, a, n); else nt(b, a, n); t = now_ms() - t; if (t < best) best = t; }
    printf("%-16s %6.1f GB/s\n", nm[m], n / 1e6 / best); }
  return ((char *)b)[100]; }
