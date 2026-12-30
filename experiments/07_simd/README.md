# 07 SIMD

## Hypothesis

A 128-bit NEON register holds 4 floats and a 256-bit AVX2 register holds 8. A kernel that fits
in L1 should therefore get close to that factor from vectors, and more when several accumulators
hide the add latency. Once the data comes from DRAM, every version should converge on the same
memory bandwidth. The auto-vectorizer should match hand-written intrinsics on simple maps such as
`saxpy`. It should leave float reductions scalar unless reassociation is allowed (`-ffast-math`,
the `release-O3-fastmath` variant). Early-exit loops (`find`) should only be vectorized by
compilers that support early breaks. Non-temporal stores should help only when the output does
not fit in cache.

## Method

| Kernel | Work per element | Bytes per element |
|---|---|---|
| `sum` | `s += x[i]` | 4 |
| `dot` | `s += x[i] * y[i]` | 8 |
| `saxpy` | `out[i] = 2 * x[i] + y[i]` | 12 |
| `add` | `out[i] = x[i] + y[i]` | 12 |
| `find` | index of the first `x[i] > 500` (the last element, so the whole array is scanned) | 4 |

Each kernel has three implementations, plus a non-temporal variant of `add`:

| Implementation | How |
|---|---|
| `scalar` | a plain loop with vectorization and interleaving disabled by pragma |
| `auto` | the same plain loop, with `__restrict` on the maps, left to the compiler and the variant's flags |
| `neon` / `avx2` | intrinsics, 16 or 32 floats per iteration with four accumulators; AVX2 is compiled with a `target` attribute and registered only if the CPU reports AVX2 and FMA |
| `add/neon-nt` / `add/avx2-nt` | non-temporal stores (`STNP` / `_mm256_stream_ps`) |

- **Sweep.** `n` is 2 Ki floats (L1), 64 Ki (L2) and 8 Mi (32 MiB per array, DRAM). One op is one element.
- **Self-check.** The inputs are small integers, so every partial sum is exact in float in any order. Every implementation must match the reference bit for bit, even under `-ffast-math`. Maps are checked element by element.
- **Origin.** The NEON `add` with `STNP` stores comes from the repository's original standalone prototype, which this experiment replaces.

## Results

Apple M1 Pro, on battery in Low Power Mode, ns per element at 2 Ki floats (L1):

| Kernel | scalar | auto, `-O3` | auto, `-ffast-math` | NEON |
|---|---|---|---|---|
| sum | 1.087 | 1.053 | 0.056 | 0.056 |
| dot | 1.447 | 1.055 | 0.078 | 0.079 |
| saxpy | 0.293 | 0.074 | 0.075 | 0.119 |
| add | 0.293 | 0.075 | 0.075 | 0.119 |
| find | 0.385 | 0.384 | 0.387 | 0.059 |

Full tables for all four variants and for DRAM: [docs/BENCHMARKS.md](../../docs/BENCHMARKS.md#07-simd).

## Explanation

A scalar float sum is bound by the three-cycle add latency, so NEON with four accumulators is
19.3 times faster, more than the vector width. The auto-vectorizer leaves reductions scalar at
`-O3` and matches the intrinsics under `-ffast-math`. It matches or beats the intrinsics on the
maps, and does not vectorize `find` in any variant. Versions do not all converge in DRAM: the
scalar sum never reaches the memory limit. Non-temporal stores gain 4% in DRAM. The generated
assembly (`scripts/dump_asm.sh`) has not been added to this write-up yet.

## Reproduce

```sh
sudo ./build/release-O3/experiments/cachelab_07_simd --out results/07.jsonl
```
