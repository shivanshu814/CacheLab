# 01 Cache hierarchy

## Hypothesis

The latency of a load depends on where the data lives. When the working set grows past each cache,
latency should step up: a few cycles in L1, about 15 to 20 cycles in L2, and more than 100 ns in
DRAM. On Apple Silicon there is also a system level cache between L2 and DRAM. Bandwidth should
fall in the same places, but less sharply, because the prefetcher hides much of the latency for
sequential access.

## Method

| Case | One op | Sweep | Counters |
|---|---|---|---|
| `latency/random` | one dependent load: `p = *p` | working set 4 KiB to 1 GiB (powers of two and 1.5x between) | core, l1d, llc |
| `bandwidth/read` | one pass that sums the working set with four accumulators | same | core, l1d |
| `bandwidth/write` | one pass that stores to every word | same | core, l1d |
| `stride/read` | one independent 8-byte load, `stride` bytes after the previous | 256 KiB and 64 MiB; stride 8 B to 4 KiB | core, l1d |

- **Latency.** There is one node per cache line, at the line size the OS reports. Each node points to the next one in a single random cycle built with Sattolo's algorithm. Every load depends on the previous one, and the next address can't be predicted, so neither out-of-order execution nor the prefetcher can hide the latency.
- **Setup.** Buffers are page-aligned and every page is touched in setup, so page faults stay out of the timed region.
- **Self-checks.**
  - The latency chain must return to its start after exactly `nodes` hops.
  - The read pass must sum to n(n-1)/2.
  - The write pass must leave the expected value in every word.
  - The strided sum must equal the number of loads.

## Results

Apple M1 Pro, `release-O3`, on battery in Low Power Mode (one cycle is 0.377 ns):

| Working set | ns per dependent load | Cycles |
|---|---|---|
| up to 128 KiB (L1) | 1.13 | 3 |
| 192 KiB to 2 MiB (L2) | 6.2 to 6.8 | 16 to 18 |
| 8 MiB | 22.4 | 60 |
| 32 MiB to 1 GiB (DRAM) | 127 to 136 | about 350 |

Sequential read bandwidth stays near 44 GiB/s from 4 KiB to 1 GiB. Full tables and charts:
[docs/BENCHMARKS.md](../../docs/BENCHMARKS.md#01-cache-hierarchy).

## Explanation

The L1 step sits exactly at the reported 128 KiB. The L2 step does not: latency starts rising
at 3 MiB, well before the reported 12 MiB, and there is no separate step for a system level
cache. Bandwidth did not fall at the cache boundaries as the hypothesis expected, because the
four-accumulator scalar loop, not memory, limits it. This run had no hardware counters, so the
`l1d_load_misses` and `dtlb_misses` checks are still open.

## Reproduce

```sh
cmake --preset release-O3 && cmake --build --preset release-O3
sudo ./build/release-O3/experiments/cachelab_01_cache_hierarchy --out results/01.jsonl
```
