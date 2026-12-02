# Faster floating point in kwemu's JIT: Neurodesk investigation

This branch is a prototype. It comes from work on running Neurodesk's arm64 neuroimaging containers in the browser ([neurodesktop.wasm](https://github.com/neurodesk/neurodesktop.wasm)). It is shared for discussion and is not a finished upstream contribution.

- [`PROPOSAL.md`](PROPOSAL.md) has the findings: a profile of real tools (niimath, FSL `bet`, numpy) under unkernel, the cost of compiled code calling back into the interpreter, the prototype's results, and a proposed plan.
- The two commits before this one are the prototype patches, on top of upstream `3ef745b`:
  1. FP fast paths that also work with FPCR.FZ set. Operands are checked for denormals, so the paths stay bit-exact.
  2. Bit-exact FMLA/FMLS on D lanes, vector and by element. This is the inner loop of OpenBLAS dgemm.
- [`bench/`](bench/) holds the micro-benchmarks (`fpbench.c`, `dgemm.c`, `callcost.c`, `fmlatest.c`) and the harness runner. Build them as static aarch64 binaries and run them with `run-harness.mjs` on kwemu's test harness.

unkernel's own test suite passes with both patches. The FMLA fast path is also checked by a 24 M-lane differential test against qemu (`bench/fmlatest.c`); upstream would need a test case for it.
