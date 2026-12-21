# CacheLab

CPU and memory performance research: reproducible experiments showing how hardware shapes
software.

| # | Experiment | Status |
|---|---|---|
| 01 | Cache hierarchy (latency staircase, bandwidth, stride) | Planned |
| 02 | Cache-line alignment | Planned |
| 03 | False sharing | Planned |
| 04 | Branch prediction | Planned |
| 05 | AoS vs SoA | Planned |
| 06 | Allocators | Planned |
| 07 | SIMD | Planned |

Every result is reported as ns/op with hardware counters (cycles, instructions, branch and cache
misses), the compiler and flags used, and the machine it ran on.

## Documents

- [docs/CACHELAB_DESIGN.md](docs/CACHELAB_DESIGN.md): architecture, harness, result schema,
  build variants, roadmap
- [docs/LEARNING.md](docs/LEARNING.md): concepts, experiment designs, exercises and reading list
- docs/BENCHMARKS.md: measured results (once there are any)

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

## Prototype

`main.cpp` is an early, standalone SIMD prototype (experiment 07): a NEON vector add over
10 million floats on a lock-free persistent thread pool, reporting min, median, p95 and effective
bandwidth for 1, 2, 4, 8 and all cores. It will move into the experiment harness once that exists.

```sh
clang++ -std=c++20 -O3 -Wall -Wextra -Wpedantic main.cpp -o benchmark
./benchmark
```
