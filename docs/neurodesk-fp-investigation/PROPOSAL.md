# Faster floating point in unkernel's arm64 JIT, for Neurodesk containers in the browser

Draft, 2 December 2026, Ashley Stewart's group (neurodesktop.wasm). Measured on an 8-vCPU AMD EPYC VM under Node 24, which uses the same V8 and wasm engine as Chrome. Other jobs shared the VM: the load average was 1–11, so times are medians of 3 runs, and ranges are given where the spread is large. unkernel npm `0.3.0-261130-3ef745b`, source at that commit.

## Summary

- **The README undersells the JIT.** At `3ef745b` it already translates most scalar and AdvSIMD floating point inline, with bit-exact fast paths (`jit/generic.zig`, `jit/vec.zig`). The README's "FP runs through the interpreter even inside compiled code" no longer holds.
- **Three gaps make neuroimaging tools fall back to the interpreter:**
  1. **FPCR.FZ set.** Every fast path requires FZ = 0. GCC's `-ffast-math`/`-Ofast` links `crtfastmath.o`, which sets FZ at startup. niimath's static build does this, so all its floating point runs through the interpreter. In compiled code an FCMP hands the rest of the block back, and every other FP op becomes an interpreter call.
  2. **FMLA/FMLS on D lanes is not translated.** This is the inner loop of OpenBLAS `dgemm_kernel_ARMV8`, which numpy, scipy and FSL's armadillo all use.
  3. **FPSR.IXC must already be set.** Code whose arithmetic happens to be exact never takes the fast paths.
- **Prototype.** I wrote patches 1 and 2, both bit-exact: unkernel's own test suite passes, and the new paths were checked by differential runs and mutants. A naive dgemm runs 2.8× faster. Two FP kernels run 5–8× faster than shipped (Josh's "5× or more") but are still 15–60× slower than native.
- **Real tools gain less.** niimath runs 2.6–3.5× faster, measured with its FZ write removed, which is equivalent to the FZ patch.
- **FSL bet already gets its gain from the JIT.** bet takes 354–368 s with the JIT off and 113–137 s with it on, about 3×. 85% of its time samples are in compiled code, so inline FP cannot give bet another 5×. Python startup does not depend on FP either.
- **"A few × native" needs more than FP.** Getting most tools there needs general improvements to code quality and warm-up.

## Profile (warm runs, 1 vCPU, MNI152 182×218×182)

| Workload | unkernel today | Interpreter only (`jit: false`) | With prototype | Native x86 | Where the time goes |
|---|---|---|---|---|---|
| niimath `-s 1` | 45.7 s (39–46) | 49–55 s | 17.4 s (13–21)¹ | ~0.3–1 s (estimate)² | FZ set: FP calls into the interpreter; FCMP hands the block back |
| niimath `-otsu` | 17.8 s (16–23) | 18–22 s | 5.1 s (3.3–5.6)¹ | not measured | same |
| FSL `bet` (6.0.7.24) | 113–137 s³ | 354–368 s | not measured | 22–27 s⁴ | 85% of time samples in compiled code: mesh code full of double-precision scalar maths, about 10% zlib (writing the `.nii.gz` output) |
| `python3 -c pass` (FSL Python 3.14) | 1.2–3.5 s | – | – | 0.03 s | cold code: decoding and blocks counting down to the JIT threshold |
| `import numpy` / `import nibabel` | 3.4–4.5 s / 10–12 s | – | – | 0.1 s / – | same |
| numpy 384² matmul | 3.9–6.2 s | – | – | 0.033 s | `dgemm_kernel_ARMV8`: 764 of its 1536 instruction words are FMLA.2D, each an interpreter call (11× the average time per instruction) |
| numpy FFT 96³ / ufuncs on 4 M values | 2.7–3.2 s / 1.5–2.8 s | – | – | 0.07–0.12 s / 0.09–0.17 s | pocketfft, libm `exp` |
| FP kernel (`bench/fpbench.c`, niimath-like), FZ set | 5.0–7.0 s | 5.1–9.4 s | 0.66–1.2 s | 0.06 s | |
| dgemm 192³ ×6 (`bench/dgemm.c`) | 3.5–3.8 s | 3.2–4.3 s | 1.2–1.3 s | 0.02 s | |

1. Measured in the real container runtime, using niimath with its single `msr fpcr` replaced by a NOP. The prototype makes FZ = 1 take the same fast paths, so this time is what the patched JIT should give. Both versions produced bit-identical output.
2. Estimated by scaling `fpbench`, whose native time and in-emulator time were both measured. The niimath x86 build itself was not run.
3. This matches Ashley's figure of about 2 minutes for bet, excluding the CVMFS load.
4. A standalone x86 `bet2` from a local container: different source version, unknown compiler flags. It is a rough reference only.

For comparison, qemu-user 10.2 runs niimath `-s 1` in 11–15 s and `fpbench` in 1.05 s.

## The cost of calling the interpreter from compiled code (Josh's point)

These numbers come from `bench/callcost.c`, a loop of four independent single-precision FADD/FMUL ops, so 20 M FP ops in total. Each op costs:

| How each FP op runs | Cost per op |
|---|---|
| Inline in the JIT (FZ = 0, or FZ = 1 with the patch) | ~3–5 ns |
| Compiled code calling the interpreter (FZ = 1 today) | ~100 ns |
| JIT off, decoded interpreter | ~100 ns |

- **The call itself costs at most ~10–20 ns.** The interpreter-only and call timings agree within noise. The call spills registers and makes a `call_indirect` through the kernel's table.
- **The remaining ~80–90 ns is the reference interpreter running the op.** The JIT's "generic" calls go to the reference implementation, which decodes the raw word and runs `fparith`/`fpu.zig`.
- **So the call path is no worse than staying in the interpreter.** It is just as slow.
- **Josh's suggested interim measure would not help.** Keeping FP-heavy blocks in the decoded interpreter means running each FP op on the interpreter, at the same ~100 ns. `jit: false` is that heuristic's best case, and it measured the same as today:
  - niimath: 49–55 s against 46 s;
  - `fpbench`: 5–9 s against 5–7 s;
  - dgemm: 3.2–4.3 s against 3.5–3.8 s.
- **Only inline emission removes both the interpreter work and the calls.** That brought the FP kernels from ~100 ns to ~5 ns per op, about 20×, and whole programs 3–8×.

Share of each profile spent in this path:

- **niimath:** 60–70%. Removing FZ alone cut `-s 1` by 62% and `-otsu` by 71%.
- **Python benchmark:** the dgemm calls are 17% of samples; most of the rest is cold CPython code.
- **bet:** at most the 15% of time samples taken outside compiled code. bet does not set FZ. Precise per-op numbers need a `-Dkwemu-stats` kernel, which I did not build.

## Prototype (`patches/`, against `3ef745b`)

**Patch 1: FZ = 1 on the fast paths** (`generic.zig` +71, `vec.zig` +70).

- With no denormal operand, FZ changes neither results nor flags. The fast paths already accept only results that are normal numbers or exact zeros.
- The FPCR guard therefore drops FZ from its mask. When FZ is set, one `if` checks that the operands are not denormal. FZ = 0 code runs no extra checks.
- Covered:
  - FADD/FSUB/FMUL/FDIV/FSQRT and their IXC-clear cold paths;
  - FMAX/FMIN(NM), FMADD family, SCVTF/UCVTF, FCVT, FCVTZS/FCVTZU;
  - FCMP, which no longer hands back;
  - vector FADD…FDIV, FMAX/FMIN, FCMxx and compares with zero, single FMLA/FMLS, FCVTZx.
- Results:
  - `fpbench` with FZ: 5.0–7.0 s → 0.66–1.2 s, with identical output;
  - FZ = 0 code is unchanged, 1.1 s either way.

**Patch 2: FMLA/FMLS on D lanes**, vector and by element (`vec.zig` +170).

- It runs the scalar double FMADD method lane by lane in `f64x2`: Dekker TwoProd, three TwoSums, an exponent window of 580..1460 and an error bound. Everything else goes to the interpreter.
- Results:
  - dgemm 3.5–3.8 s → 1.2–1.3 s;
  - a 24 M-lane random differential test (`bench/fmlatest.c`) gives the same hash as qemu and as the shipped interpreter.

**Tests.**

- `zig build test` passes: 344 checks, plus the wasm64+JIT unit tests with and without SIMD, against qemu-aarch64.
- Mutating patch 1's denormal checks makes it fail in both families: the scalar FP fast-path tests, the AdvSIMD FP tests, `fptest` and `simdfptest`.
- A mutant of patch 2's fast-path result was not caught by the suite, only by `fmlatest`. Upstream would need a known-answer or fuzz case with in-range D lanes and IXC set.

**Headroom.** On `fpbench`, removing every FPCR/FPSR guard (unsafe, upper bound) saves another ~25%. Checking FPCR and IXC once at region entry could recover most of that.

## Proposed changes

| # | Change | Expected gain | Effort |
|---|---|---|---|
| 1 | FZ = 1 on the fast paths (patch 1) | 3–8× for gcc `-ffast-math`/`-Ofast` binaries: niimath, likely others built with "make static" | done; ~1 day to upstream (tests, notes) |
| 2 | FMLA/FMLS on D lanes (patch 2) | ~3× on dgemm-shaped code, so numpy/scipy/armadillo BLAS | done; ~2 days with a fuzz case |
| 3 | Compute IXC on the fast path when it is clear, instead of calling the interpreter: TwoSum already gives the error | avoids 3× cliffs on exact data, as seen in dgemm | ~2 days |
| 4 | Translate FADDP, FCVTL/FCVTN, LD2–4/ST2–4, FMLA.2D's cousins (FMUL by element on D lanes, FRINTx) | removes the remaining FP calls in BLAS, FFT and image kernels | ~1 week |
| 5 | Check FPCR and IXC once per region | ~1.25× on FP loops | ~1 week; touches the region prologue and MSR FPCR/FPSR handling |
| 6 | LDP/STP Q that cross a page: split the access instead of handing back (dgemm: 155 K hand-backs, each running the rest of a pass in the interpreter) | dgemm-class loops | ~2–3 days |

Changes 1–2 are ready. Changes 3–6 are the next step for FP. None of them changes the 15–60× that remains even in fully compiled FP code. That remainder comes from TLB checks on every access, guest registers held in locals, and bit-exactness checks on every lane. Closing it needs register allocation across regions and hoisting of loop-invariant TLB checks: general JIT work that upstream rejected once (kwemu.md, "Rejected designs").

## Option B: translate binaries ahead of time at CVMFS publish

This is feasible in principle: AArch64 is fixed-width, and CVMFS content hashes make natural cache keys.

**Costs:**

- **The emitted code is tied to one session today.** It depends on block-table positions and absolute PCs. Upstream measured that ASLR re-decodes PIE code, and that "persisted translations do not carry over" because V8 compiles stored bytes as slowly as new ones.
- **An AOT format would need its own design:** PC-relative code, linkage that looks up blocks by PC, and an import API in kwemu.
- **Size:** the JIT emitted 55 MB of wasm for one bet run.
- **Runtime-generated code still needs the JIT.** This covers Julia, Java (QuPath, Nextflow) and V8, and dlopen'd plugins work only if they too were translated.

**Gain:** it removes warm-up, which dominates Python startup and imports at 35–100× native. It does not remove per-instruction bit-exactness checks.

**Effort:** months, and it couples Neurodesk's publishing pipeline to kwemu internals. I recommend improving the JIT first.

## Cheap wins

- **Cache JIT output across sessions in IndexedDB.** Small gain: compiling took 0.1 s of a 45 s niimath run, 2.1 s of a 39 s Python run and 5.1 s of a 120 s bet run. V8 does not reuse the compile. A cached list of hot blocks per binary, compiled eagerly at first entry, would help short Python commands more.
- **Use more vCPUs for OpenMP tools.** niimath `-s 1` took 30.7 s on 2 vCPUs against ~45 s on 1. Upstream reports 1.6–1.9× at 2 CPUs and 3.3–3.6× at 4 in Chrome. The containers page should boot with `cpus` set to `navigator.hardwareConcurrency`, up to 4.

## Risks

- **Bit-exactness.** Each fast path must prove that Arm and wasm agree on the result and on FPSR. The suite caught mutants of patch 1, but not of patch 2's fast path until I added `fmlatest`.
- **Maintenance.** Patch 2 adds about 170 lines of numerical code. It mirrors the existing scalar method.
- **Upstream acceptance.** Upstream has tuned for Node, Bun and Claude Code; FP-heavy science tools are new.
- **Coverage.** FZ appeared in 1 of 9 containers I scanned (niimath). It was absent from ANTs, elastix, niftyreg, dcm2niix, LayNii, lipsia, tpcclib and FSL, so patch 1's reach is narrower than its niimath gain suggests.

## Recommended plan

1. Offer patches 1 and 2 upstream with tests: an FZ known-answer test exists already; add an in-range D-lane FMLA fuzz case. Ship niimath's 3× gain.
2. Do changes 3, 4 and 6, guided by a `-Dkwemu-stats` kernel run on bet and numpy, which needs `kernel/build.sh stats`.
3. Boot the container page with up to 4 vCPUs.
4. Revisit AOT only if Python startup and imports become the bottleneck, as part of a shared design with upstream.
5. Set expectations: these changes bring FP-bound tools from roughly 50–150× native to 15–50×. Getting under ~10× needs general JIT work or native WASI builds. The QSMxT WASI build already runs at 1.1–1.4× native.

The patches are the two commits on this branch (`neurodesk/fp-fast-paths`). The benchmark sources are in `bench/` next to this file.
