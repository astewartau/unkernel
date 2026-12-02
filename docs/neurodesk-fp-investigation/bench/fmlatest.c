// Differential test for FMLA/FMLS (vector 2D and by element): hashes the bits of every result
// over random operands (wide exponent spread incl. zeros, near-ties, cancellation).
#include <arm_neon.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>
static uint64_t s = 88172645463325252ull;
static inline uint64_t rnd(void) { s ^= s << 13; s ^= s >> 7; s ^= s << 17; return s; }
static double rd(void) {
  uint64_t r = rnd(); int k = r & 15;
  if (k == 0) return 0.0;
  if (k == 1) return -0.0;
  uint64_t e = (k < 10) ? 1023 - 20 + (r >> 8) % 40 : 600 + (r >> 8) % 840;  // mostly moderate, some wide
  uint64_t bits = ((r >> 63) << 63) | (e << 52) | (rnd() & 0xfffffffffffffull);
  if (k == 15) bits &= ~0xffffffull; // short mantissas: exact products, ties
  double d; memcpy(&d, &bits, 8); return d;
}
int main(void) {
  volatile double x = 1.0 / 3.0; (void)x; // sets FPSR.IXC like real programs do early
  uint64_t h = 1469598103934665603ull; double acc[2] = {0, 0};
  for (int i = 0; i < 3000000; i++) {
    float64x2_t a = {rd(), rd()}, b = {rd(), rd()}, c = {rd(), rd()};
    if (i & 1) { c = vaddq_f64(vld1q_f64(acc), c); }
    float64x2_t r1 = vfmaq_f64(c, a, b), r2 = vfmsq_f64(c, a, b), r3 = vfmaq_laneq_f64(c, a, b, 1), r4 = vfmsq_laneq_f64(c, a, b, 0);
    uint64_t v[8]; memcpy(v, &r1, 16); memcpy(v + 2, &r2, 16); memcpy(v + 4, &r3, 16); memcpy(v + 6, &r4, 16);
    for (int j = 0; j < 8; j++) h = (h ^ v[j]) * 1099511628211ull;
    vst1q_f64(acc, vmulq_n_f64(r1, 1e-3));
  }
  uint64_t fpsr; __asm__ volatile("mrs %0, fpsr" : "=r"(fpsr));
  printf("fmla2d hash %016llx fpsr %llx\n", (unsigned long long)h, (unsigned long long)fpsr);
  return 0;
}
