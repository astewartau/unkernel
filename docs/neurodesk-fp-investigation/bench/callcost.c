// Per-op cost of scalar FP in compiled code: a loop of 4 dependent-free FADD/FMUL (single) per iteration.
// argv[1] "fz": set FPCR.FZ (the shipped JIT then calls the interpreter for each FP op).
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <stdlib.h>
int main(int argc, char **argv) {
  if (argc > 1 && !strcmp(argv[1], "fz")) { uint64_t v = 1 << 24; __asm__ volatile("msr fpcr, %0" :: "r"(v)); }
  volatile float seed = 1.0001f; float a = seed, b = seed * 0.5f, c = seed * 0.25f, d = seed * 0.125f, k = seed * 0.9999f;
  long n = argc > 2 ? atol(argv[2]) : 5000000;
  for (long i = 0; i < n; i++) { a = a * k; b = b + k; c = c * k; d = d + c; }
  printf("%a %a %a %a\n", a, b, c, d); return 0;
}
