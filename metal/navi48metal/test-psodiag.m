#import <Foundation/Foundation.h>
#import <objc/runtime.h>
#include "n48_psodiag.h"
static int fails;
#define T(c) do { if (!(c)) { printf("FAIL %s\n", #c); fails++; } } while (0)
__attribute__((noinline)) static void caller(char *f, size_t n) { n48pd_frames(f, n, 1, 7); }
int main(void) { setvbuf(stdout, NULL, _IONBF, 0); @autoreleasepool {
  T(!strcmp(n48pd_base("/a/b/c.dylib"), "c.dylib")); T(!strcmp(n48pd_base("x"), "x")); T(!strcmp(n48pd_base(NULL), "?"));
  T(n48pd_take(0, 24, 256) && n48pd_take(23, 24, 256) && !n48pd_take(24, 24, 256) && n48pd_take(256, 24, 256) && !n48pd_take(300, 24, 256));
  char w[160], f[820];
  n48pd_what(NULL, w, sizeof w); T(!strcmp(w, "nil")); printf("%s\n", w);
  NSObject *o = [NSObject new]; n48pd_what((__bridge const void *)o, w, sizeof w); printf("%s\n", w); T(strstr(w, "OBJC_CLASS_$_NSObject") != NULL);
  NSMutableArray *a = [NSMutableArray array]; n48pd_what((__bridge const void *)a, w, sizeof w); printf("%s\n", w); T(strstr(w, "live block") != NULL);
  void *freed = malloc(64); free(freed); n48pd_what(freed, w, sizeof w); printf("%s\n", w);
  caller(f, sizeof f); printf("frames: %s\n", f); T(strstr(f, "test-psodiag") != NULL); T(strlen(f) < sizeof f);
  char small[40]; n48pd_frames(small, sizeof small, 0, 7); T(strlen(small) < sizeof small);
  printf(fails ? "test-psodiag: %d FAIL\n" : "test-psodiag: PASS\n", fails); return fails != 0; } }
