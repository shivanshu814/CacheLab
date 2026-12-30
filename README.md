# CacheLab

CPU and memory performance research: reproducible experiments showing how hardware shapes
software.

| # | Experiment | Status | Headline result |
|---|---|---|---|
| 01 | [Cache hierarchy (latency staircase, bandwidth, stride)](experiments/01_cache_hierarchy) | Measured on Apple M1 Pro | 1.13 ns per load in L1, about 6.8 ns in L2, about 130 ns in DRAM |
| 02 | [Cache-line alignment](experiments/02_line_alignment) | Measured on Apple M1 Pro | A page-split load costs 32x; a line-split load costs nothing extra |
| 03 | [False sharing](experiments/03_false_sharing) | Measured on Apple M1 Pro | 8 threads in one line: 205 ns per increment against 2.76 ns padded (74x) |
| 04 | [Branch prediction](experiments/04_branch_prediction) | Measured on Apple M1 Pro | Random 50% branch 3.87 ns per element against 0.38 ns sorted |
| 05 | [AoS vs SoA](experiments/05_aos_soa) | Measured on Apple M1 Pro | SoA up to 15.5x faster than AoS with one field touched |
| 06 | [Allocators](experiments/06_allocators) | Measured on Apple M1 Pro | Bump arena 1.02 ns against 20.4 ns for `malloc` + `free` |
| 07 | [SIMD](experiments/07_simd) | Measured on Apple M1 Pro | NEON with four accumulators sums floats 19.3x faster than scalar |

Every result is reported as ns/op with the compiler and flags used, the machine it ran on and its
power state, plus hardware counters (cycles, instructions, branch and cache misses) when the run
has access to them.

The current results were measured on battery in Low Power Mode and without counters, so read the
ratios, not the absolute times. Conditions, every table and the open questions are in
[docs/BENCHMARKS.md](docs/BENCHMARKS.md).

## Documents

- [docs/CACHELAB_DESIGN.md](docs/CACHELAB_DESIGN.md): architecture, harness, result schema,
  build variants, roadmap
- [docs/LEARNING.md](docs/LEARNING.md): concepts, experiment designs, exercises and reading list
- [docs/BENCHMARKS.md](docs/BENCHMARKS.md): measured results, conditions and open questions

## Running everything

```sh
scripts/run_all.sh --sudo                 # every variant; sudo only for the runs, for kperf counters
scripts/plot.py results/<machine>/<date>/release-O3          # SVG charts into docs/img
scripts/compare.py results/.../release-O3-novec results/.../release-O3   # markdown diff table
scripts/dump_asm.sh release-O3-fastmath 07_simd 'autovec::sum'           # what the compiler made
```

For stable numbers on a laptop: plug in, turn Low Power Mode off, close other apps. Every result
records the power state, so a run on battery is visible in the data.

## Platforms

- macOS on Apple Silicon (primary; counters via kperf, needs `sudo`)
- Linux on x86-64 (counters via `perf_event_open`)

