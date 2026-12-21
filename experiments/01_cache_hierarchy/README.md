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

Measured in the full run. See [docs/BENCHMARKS.md](../../docs/BENCHMARKS.md#01-cache-hierarchy).

## Explanation

Filled in from the counters of the full run: `l1d_load_misses` per op should go from 0 to 1 at
the L1 boundary, and `dtlb_misses` should rise once the working set passes the TLB reach.

## Reproduce

```sh
cmake --preset release-O3 && cmake --build --preset release-O3
sudo ./build/release-O3/experiments/cachelab_01_cache_hierarchy --out results/01.jsonl
```
