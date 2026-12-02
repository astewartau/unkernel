// Naive blocked double matmul (C += A*B) that clang vectorizes to FMLA v.2d; 192x192, 6 reps.
#include <stdio.h>
#include <stdlib.h>
#define N 192
static double A[N][N], B[N][N], C[N][N];
int main(void) {
  volatile double one = 1.0, three = 3.0; volatile double third = one / three; (void)third; // a real inexact op sets FPSR.IXC, as in almost any program
  unsigned r = 1; for (int i = 0; i < N; i++) for (int j = 0; j < N; j++) { r = r * 1103515245u + 12345u; A[i][j] = ((r >> 8) & 0xffff) / 65536.0 - 0.5; r = r * 1103515245u + 12345u; B[i][j] = ((r >> 8) & 0xffff) / 65536.0 - 0.5; }
  for (int rep = 0; rep < 6; rep++)
    for (int i = 0; i < N; i++) for (int k = 0; k < N; k++) { double a = A[i][k]; for (int j = 0; j < N; j++) C[i][j] += a * B[k][j]; }
  double s = 0; for (int i = 0; i < N; i++) for (int j = 0; j < N; j++) s += C[i][j] * (i + 1) * (j + 2);
  printf("dgemm checksum %.17g\n", s); return 0;
}
