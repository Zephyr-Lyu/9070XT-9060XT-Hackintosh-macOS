#include <stdio.h>
#include "n48_mac1.h"
int main(void) { int f = 0;
#define T(e, want) do { int g_ = (e); if (g_ != (want)) { printf("FAIL %s = %d\n", #e, g_); f++; } } while (0)
  T(n48mac1_answer(2001, 0, 1, 0), 1);
  T(n48mac1_answer(2001, 1, 1, 0), 0);   // WindowServer unchanged
  T(n48mac1_answer(2001, 0, 0, 0), 0);   // no BC -> no Mac1
  T(n48mac1_answer(2001, 0, 1, 1), 0);   // kill file
  long other[] = {1001, 1007, 2002, 3001, 4001, 5001, 5002, 0, -1};
  for (unsigned i = 0; i < sizeof other / sizeof *other; i++) T(n48mac1_answer(other[i], 0, 1, 0), 0);
  printf(f ? "test-mac1: %d FAIL\n" : "test-mac1: PASS\n", f); return f != 0; }
