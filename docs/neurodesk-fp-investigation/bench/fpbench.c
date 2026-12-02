// FP kernels shaped like niimath's hot loops (blur_row, robust range, Otsu histogram)
// and a numpy-like double dot product. argv[1]: "fz" sets FPCR.FZ as gcc's crtfastmath does.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <stdint.h>
#define NX 182
#define NY 218
#define NZ 40
static void blur_row(const float *tmp, float *row, int nx, int c, const float *kc, const float *kw) {
  int x = 0;
  for (; x < c; x++) { float s = 0; for (int i = -x; i <= c; i++) s += tmp[x + i] * kc[i]; row[x] = s * kw[x]; }
  for (; x + 8 <= nx - c; x += 8) {
    float s0 = 0, s1 = 0, s2 = 0, s3 = 0, s4 = 0, s5 = 0, s6 = 0, s7 = 0;
    for (int i = -c; i <= c; i++) { float w = kc[i]; const float *t = tmp + x + i;
      s0 += t[0] * w; s1 += t[1] * w; s2 += t[2] * w; s3 += t[3] * w; s4 += t[4] * w; s5 += t[5] * w; s6 += t[6] * w; s7 += t[7] * w; }
    row[x] = s0 * kw[x]; row[x+1] = s1 * kw[x+1]; row[x+2] = s2 * kw[x+2]; row[x+3] = s3 * kw[x+3];
    row[x+4] = s4 * kw[x+4]; row[x+5] = s5 * kw[x+5]; row[x+6] = s6 * kw[x+6]; row[x+7] = s7 * kw[x+7];
  }
  for (; x < nx; x++) { float s = 0; int hi = nx - 1 - x < c ? nx - 1 - x : c; for (int i = -c; i <= hi; i++) s += tmp[x + i] * kc[i]; row[x] = s * kw[x]; }
}
int main(int argc, char **argv) {
#ifdef __aarch64__
  if (argc > 1 && !strcmp(argv[1], "fz")) { uint64_t v = 1 << 24; __asm__ volatile("msr fpcr, %0" :: "r"(v)); }
#endif
  size_t n = (size_t)NX * NY * NZ;
  float *img = malloc(n * 4), *tmp = malloc(NX * 4);
  uint32_t r = 12345;
  for (size_t i = 0; i < n; i++) { r = r * 1103515245u + 12345u; img[i] = (r >> 8) * (1.0f / 16777216.0f) * 1000.0f; }
  int c = 3; float k[7], kw[NX]; for (int i = -c; i <= c; i++) k[i + c] = expf(-(float)(i * i) / 2.0f);
  for (int x = 0; x < NX; x++) { float w = 0; for (int i = -c; i <= c; i++) if (x + i >= 0 && x + i < NX) w += k[i + c]; kw[x] = 1 / w; }
  for (int pass = 0; pass < 3; pass++)
    for (size_t y = 0; y < (size_t)NY * NZ; y++) { memcpy(tmp, img + y * NX, NX * 4); blur_row(tmp, img + y * NX, NX, c, k + c, kw); }
  // robust range
  float mn = INFINITY, mx = -INFINITY; size_t nz = 0;
  for (size_t i = 0; i < n; i++) { float v = img[i]; if (!(v >= -1e30 && v <= 1e30)) continue; if (v == 0.0) nz++; mn = fminf(v, mn); mx = fmaxf(v, mx); }
  // histogram + otsu
  static size_t hist[1001]; float scl = 1000 / (mx - mn);
  for (size_t i = 0; i < n; i++) { int b = (int)((img[i] - mn) * scl); if (b < 0) b = 0; if (b > 1000) b = 1000; hist[b]++; }
  double best = -1; int bt = 0, sumB = 0; double tot = 0, wB = 0; for (int i = 0; i < 1001; i++) tot += (double)i * hist[i];
  double sB = 0; for (int t = 0; t < 1001; t++) { wB += hist[t]; if (wB == 0) continue; double wF = n - wB; if (wF == 0) break; sB += (double)t * hist[t];
    double mB = sB / wB, mF = (tot - sB) / wF, bv = wB * wF * (mB - mF) * (mB - mF); if (bv > best) { best = bv; bt = t; } }
  // double dot products (numpy-like)
  double *a = malloc(n * 8); for (size_t i = 0; i < n; i++) a[i] = img[i] * 1e-3;
  double d = 0; for (int rep = 0; rep < 4; rep++) for (size_t i = 0; i < n; i++) d += a[i] * a[(i * 7) % n];
  uint32_t h = 2166136261u; for (size_t i = 0; i < n; i++) { uint32_t u; memcpy(&u, &img[i], 4); h = (h ^ u) * 16777619u; }
  printf("mn %.6g mx %.6g zeros %zu otsu %d dot %.17g hash %08x\n", mn, mx, nz, bt, d, h);
  return sumB;
}
