# Benchmarks

Measured results for every experiment. Raw data is in
[`results/apple-m1-pro-32g/2026-12-30/`](../results/apple-m1-pro-32g/2026-12-30), one JSON
Lines file per experiment and build variant; the charts in `docs/img` are drawn from it by
`scripts/plot.py`.

Reproduce:

```sh
scripts/run_all.sh                                             # all variants, all experiments
scripts/plot.py results/apple-m1-pro-32g/2026-12-30/release-O3  # charts into docs/img
scripts/compare.py results/.../release-O3 results/.../release-O3-fastmath
```

## Setup

| | |
|---|---|
| Machine | Apple M1 Pro, 8 performance + 2 efficiency cores, 32 GB |
| Caches (as the OS reports them) | L1d 128 KiB, L2 12 MiB, no L3; 128-byte lines; 16 KiB pages |
| OS | macOS 27.0 |
| Compiler | Apple clang 21.0.0 |
| Flags | `-O3 -DNDEBUG -g -fno-omit-frame-pointer`, C++20 (`release-O3`) |
| Commit | `9cb18b2` |
| Date | 2026-12-30 |
| Sampling | 15 samples per point, each at least 50 ms; the median is reported |
| Timer | resolution 41 ns, overhead 11.2 ns per read |
| Thread QoS | interactive (macOS cannot pin threads) |

### Read this before the numbers

- **Power state: on battery, in Low Power Mode.** Every result file records
  `"power":"battery,low-power-mode"`. The empty loop takes 0.377 ns per iteration, one cycle
  at about 2.65 GHz, against the 3.2 GHz the performance cores reach on mains power. Absolute
  times here are therefore slower than this machine's best. Ratios within a table were
  measured in the same state and are the reliable part. The "cycles" columns divide by
  0.377 ns.
- **No hardware counters.** kperf needs `sudo` on macOS and this run did not use it, so every
  file says `"counters":"unavailable"`. Where an explanation would need a counter to confirm
  it, the text says so.
- **Noise.** A point is marked noisy when its robust coefficient of variation is above 3%.
  Counts of noisy points are given per experiment. Multi-threaded points on a laptop that
  cannot pin threads are noisy almost by construction.
- **Variants.** The whole suite ran under `release-O3`. Experiments 04, 05 and 07, the ones
  whose results depend on vectorization and floating-point flags, also ran under
  `release-O3-native`, `release-O3-novec` and `release-O3-fastmath`.
- **Self-checks.** A separate `--quick --validate` pass ran every case's self-check; all
  passed. The unit suite (68 tests) passes under the `debug` (ASan + UBSan), `tsan` and
  `release-O3` presets; one counter test is skipped without `sudo`.

Baseline from `00_noop`: empty loop 0.377 ns per iteration, a dependent integer add chain
0.377 ns per add, one clock read 14.4 ns.

## 01 Cache hierarchy

131 points, 22 noisy (all in the transition regions and the largest writes).

### Latency of one dependent load

![latency](img/01_cache_hierarchy/latency_random.svg)

| Working set | ns per load | Cycles |
|---|---|---|
| 4 KiB | 1.13 | 3 |
| 32 KiB | 1.13 | 3 |
| 128 KiB | 1.13 | 3 |
| 192 KiB | 6.19 | 16 |
| 1 MiB | 6.77 | 18 |
| 2 MiB | 6.84 | 18 |
| 4 MiB | 8.31 | 22 |
| 8 MiB | 22.4 | 60 |
| 12 MiB | 40.9 | 108 |
| 16 MiB | 51.6 | 137 |
| 32 MiB | 127 | 338 |
| 256 MiB | 132 | 350 |
| 1 GiB | 136 | 360 |

- **L1 is exact.** Latency is flat at 3 cycles up to 128 KiB, the reported L1d size, and
  jumps at the next point.
- **L2 is a plateau, then a slope.** 16 to 18 cycles from 192 KiB to 2 MiB, which matches
  the hypothesis. But latency starts to rise at 3 MiB and has more than tripled by 8 MiB,
  well before the reported 12 MiB L2 size. The hypothesis of a clean step at the L2 size is
  not what was measured. Candidates are TLB reach and the L2 being shared between cores;
  without `dtlb_misses` this run cannot tell them apart.
- **DRAM is 127 to 136 ns** from 32 MiB up, above the 100 ns the hypothesis expected, and
  still creeping upward at 1 GiB.
- **No separate system-level-cache step is visible** between L2 and DRAM, only the slope.

### Bandwidth

| Working set | Read GiB/s | Write GiB/s |
|---|---|---|
| 4 KiB | 44.6 | 58.7 |
| 128 KiB | 45.2 | 53.6 |
| 1 MiB | 45.9 | 52.6 |
| 8 MiB | 43.4 | 52.8 |
| 64 MiB | 43.7 | 44.5 |
| 1 GiB | 43.3 | 52.1 |

Sequential bandwidth is almost flat from L1 to 1 GiB. The hypothesis expected it to fall at
each cache boundary, only less sharply than latency; it barely falls at all. The read loop
is four scalar accumulators, so in cache it is limited by the loop, not by memory, and the
prefetcher keeps DRAM up with it. This case does not measure the machine's peak bandwidth.

### Stride

| Stride | 256 KiB working set (ns per load) | 64 MiB working set (ns per load) |
|---|---|---|
| 8 B | 0.31 | 0.31 |
| 16 B | 0.30 | 0.32 |
| 32 B | 0.38 | 0.58 |
| 64 B | 0.69 | 1.11 |
| 128 B | 0.72 | 2.90 |
| 256 B | 0.73 | 3.06 |
| 512 B | 0.75 | 2.30 |
| 1024 B | 0.75 | 2.44 |
| 2048 B | 0.52 | 2.40 |
| 4096 B | 0.52 | 3.51 |

In DRAM the cost per load climbs until the stride reaches one 128-byte line (2.90 ns) and
then stays between 2.3 and 3.5 ns: once every load is a new line, a bigger stride does not
cost more. That is the line size showing up in a timing.

## 02 Line alignment

138 points, 3 noisy.

- **Loads do not care.** An 8-byte load costs 0.377 to 0.386 ns at every one of the 64
  offsets, including the ones that cross a 64-byte boundary (offset 60) and the 128-byte
  line boundary (offset 124). The hypothesis that a line-spanning load costs more is not
  supported on this core.
- **Stores care about 16 bytes, not about the line.** A store costs 0.40 ns, except at every
  offset equal to 12 modulo 16, where the 8-byte store crosses a 16-byte boundary and costs
  0.47 ns (+17%). Crossing the 128-byte line at offset 124 costs the same 0.47 ns, no more.
- **One outlier.** The store at offset 252 costs 0.93 ns. It is the only one that runs past
  the end of its 256-byte block into the next block. The cause is not established.
**A page split is the expensive one.**

| Bytes before the page end | ns per 8-byte load |
|---|---|
| 64 | 0.88 |
| 8 | 0.86 |
| 4 | 27.6 |
| 1 | 27.9 |

A load that spans two 16 KiB pages costs about 32 times one that does not.

**Packing wins.**

| Records | natural 16 B (ns per record) | packed 9 B (ns per record) | packed / natural |
|---|---|---|---|
| 4,096 | 0.236 | 0.137 | 0.58 |
| 262,144 | 0.237 | 0.181 | 0.76 |
| 4,194,304 | 0.285 | 0.191 | 0.67 |

The packed scan is faster at every size, including the one that fits in L1, even though
every `value` is misaligned. That fits the load result above: misaligned loads are free
here, so fewer bytes per record is pure gain.

## 03 False sharing

35 points, 20 noisy (every multi-threaded point with contention).

![atomic add](img/03_false_sharing/private_atomic-add.svg)

One relaxed `fetch_add` per thread, each on its own counter, ns per increment:

| Threads | pad 8 B | pad 64 B | pad 128 B | pad 8 / pad 128 |
|---|---|---|---|---|
| 1 | 2.49 | 2.48 | 2.48 | 1.0x |
| 2 | 12.3 | 3.11 | 2.48 | 5.0x |
| 4 | 73.0 | 4.73 | 2.52 | 29x |
| 8 | 205 | 7.23 | 2.76 | 74x |
| 10 | 422 | 7.69 | 3.14 | 135x |

One `fetch_add` by every thread on a single shared counter:

| Threads | ns per increment |
|---|---|
| 1 | 2.50 |
| 2 | 14.2 |
| 4 | 65.7 |
| 8 | 218 |
| 10 | 441 |

- **Falsely shared counters cost the same as a truly shared one**: 205 against 218 ns at 8
  threads. The hypothesis said the cost could approach true sharing; it matches it.
- **64 bytes is not enough on Apple Silicon.** A pad of 64 leaves pairs of counters in one
  128-byte line: 7.23 ns at 8 threads, 2.6 times the 2.76 ns of a 128-byte pad.
- **With its own line a counter does not slow down**: 2.48 ns at 1 thread, 2.76 ns at 8.
- **10 threads includes the 2 efficiency cores**, which is why every column rises there.

A plain increment (relaxed load, add, relaxed store) is far less sensitive:

| Threads | pad 8 B | pad 64 B | pad 128 B | pad 8 / pad 128 |
|---|---|---|---|---|
| 1 | 2.46 | 2.46 | 2.46 | 1.0x |
| 2 | 2.57 | 2.49 | 2.46 | 1.0x |
| 4 | 2.65 | 2.52 | 2.46 | 1.1x |
| 8 | 3.57 | 2.68 | 2.65 | 1.4x |
| 10 | 4.44 | 3.68 | 3.07 | 1.4x |

The hypothesis expected the packed cost to grow with the thread count for this case too. It
grows by 1.4x, not 74x. The likely reason is that a plain store can sit in the store buffer
while the line is elsewhere, where an atomic read-modify-write must own the line for every
operation; `l1d_store_misses` would confirm it and was not available.

## 04 Branch prediction

59 points, 1 noisy.

![threshold](img/04_branch_prediction/threshold_branchy.svg)

ns per element, `if (v >= 128) sum += v` over 64 KiB:

| Taken | branchy, random | branchy, sorted | branchless |
|---|---|---|---|
| 0% | 0.38 | 0.38 | 0.42 |
| 10% | 1.16 | 0.38 | 0.42 |
| 20% | 1.85 | 0.38 | 0.42 |
| 30% | 2.59 | 0.38 | 0.42 |
| 40% | 3.38 | 0.38 | 0.42 |
| 50% | 3.87 | 0.38 | 0.42 |
| 60% | 3.29 | 0.38 | 0.42 |
| 70% | 2.47 | 0.38 | 0.42 |
| 80% | 1.78 | 0.38 | 0.42 |
| 90% | 1.14 | 0.38 | 0.42 |
| 100% | 0.38 | 0.38 | 0.42 |

All four parts of the hypothesis hold. Random data peaks at 50% and is symmetric around it;
sorted data and the branchless version are flat. At 50% half the branches are mispredicted
and an element costs 3.49 ns more than a predicted one, so one misprediction costs about
7.0 ns, or 18 to 19 cycles, inside the 13 to 20 the hypothesis gave.

The branchless version costs 0.04 ns more than a predicted branch and 9 times less than an
unpredictable one.

A repeating random pattern, by period:

| Period | ns per element |
|---|---|
| 2 | 0.38 |
| 4 | 0.38 |
| 8 | 0.57 |
| 16 | 0.62 |
| 32 | 0.73 |
| 64 | 0.72 |
| 256 | 0.73 |
| 1024 | 0.73 |
| 4096 | 0.79 |
| 8192 | 1.92 |
| 16384 | 3.01 |
| 32768 | 3.60 |

Periods of 2 and 4 are predicted perfectly. From 32 to 4,096 the cost holds at about
0.73 ns, roughly one misprediction in twenty elements. The predictor loses the pattern
between 4,096 and 16,384.

Flags do not matter here, as they should not: at 50% random the four variants measure 3.87,
3.85, 3.88 and 3.90 ns.

## 05 AoS vs SoA

45 points per variant, 1 noisy in `release-O3`. ns per particle.

**2 Ki particles (L1)**

| Fields touched | AoS | SoA | AoSoA-8 | AoS / SoA |
|---|---|---|---|---|
| 1 | 0.330 | 0.061 | 0.102 | 5.4x |
| 2 | 0.371 | 0.077 | 0.152 | 4.8x |
| 4 | 0.649 | 0.152 | 0.204 | 4.3x |
| 8 | 1.224 | 0.300 | 0.327 | 4.1x |
| 16 | 2.415 | 1.186 | 0.616 | 2.0x |

**32 Ki particles (L2)**

| Fields touched | AoS | SoA | AoSoA-8 | AoS / SoA |
|---|---|---|---|---|
| 1 | 0.954 | 0.062 | 0.199 | 15.5x |
| 2 | 1.063 | 0.136 | 0.289 | 7.8x |
| 4 | 1.274 | 0.271 | 0.336 | 4.7x |
| 8 | 1.705 | 0.542 | 0.582 | 3.1x |
| 16 | 2.597 | 1.086 | 1.080 | 2.4x |

**2 Mi particles (DRAM)**

| Fields touched | AoS | SoA | AoSoA-8 | AoS / SoA |
|---|---|---|---|---|
| 1 | 1.318 | 0.108 | 0.782 | 12.2x |
| 2 | 1.285 | 0.146 | 1.346 | 8.8x |
| 4 | 1.432 | 0.276 | 2.073 | 5.2x |
| 8 | 1.793 | 0.579 | 1.934 | 3.1x |
| 16 | 2.667 | 1.178 | 1.304 | 2.3x |

- **SoA wins by up to 15.5x** with one field, close to the 16x the hypothesis put as the
  ceiling, and the gap shrinks as more fields are touched.
- **The gap does not vanish at 16 fields.** It stays at 2.0x to 2.4x. The hypothesis said it
  would close; with every field touched both layouts move the same bytes, so what is left is
  code generation, not layout.
- **AoSoA-8 does not keep SoA's advantage out of cache.** It is the best layout at 16 fields
  in L1 (0.616 ns) and worse than AoS from 2 to 8 fields in DRAM.

How much of the SoA win is vectorization? One field, by variant:

| Variant | AoS, L1 | SoA, L1 | AoS, DRAM | SoA, DRAM |
|---|---|---|---|---|
| `release-O3` | 0.330 | 0.061 | 1.318 | 0.108 |
| `release-O3-native` | 0.328 | 0.061 | 1.251 | 0.090 |
| `release-O3-fastmath` | 0.330 | 0.062 | 1.266 | 0.108 |
| `release-O3-novec` | 0.390 | 0.385 | 1.260 | 0.475 |

With vectorization off, AoS and SoA cost the same in L1 (0.390 against 0.385 ns). So in
cache the whole 5.4x is SIMD, which the SoA layout makes possible. In DRAM SoA is still 2.7x
faster with vectorization off: that part is the layout moving fewer bytes.

## 06 Allocators

28 points, 1 noisy.

ns per allocation (and its release):

| Size | `malloc` + `free` | pmr pool | pmr monotonic | bump arena |
|---|---|---|---|---|
| 16 B | 20.4 | 370 | 2.99 | 1.02 |
| 64 B | 21.9 | 368 | 2.99 | 1.02 |
| 256 B | 23.6 | 1,191 | 3.20 | 1.60 |
| 4096 B | 41.6 | 1,884 | 3.17 | 2.09 |

- **A bump arena is 20 times cheaper than `malloc`** (1.02 against 20.4 ns at 16 bytes), in
  line with the order of magnitude the hypothesis expected.
- **`std::pmr::unsynchronized_pool_resource` is the slowest by far** in this pattern, 17 to
  50 times `malloc`. That was not expected and has not been investigated; the case frees in
  a shuffled order in batches of 1024, which may be the pool's worst case. Do not read it as
  a general verdict on the pool resource.
- **`malloc` slows down under contention**: 21.8 ns on 1 thread, 48.0 ns on 4, 94.9 ns on
  all 10.

ns per node visited in a linked list of 32-byte nodes:

| Nodes | arena | fresh `malloc` | `malloc` after churn |
|---|---|---|---|
| 4,096 | 1.14 | 1.23 | 1.13 |
| 131,072 | 1.30 | 1.30 | 1.30 |
| 2,097,152 | 1.29 | 1.30 | 1.30 |

**The layout hypothesis failed.** A list built in holes left by heap churn traverses exactly
as fast as one built in an arena, at every size. On this allocator, with nodes of one small
size class, the churned heap still hands back addresses the traversal can follow cheaply.
A churn pattern with mixed node sizes, or shuffled list order, would be a fairer test.

## 07 SIMD

48 points per variant; 1 noisy in `release-O3`. ns per element; L1 is 2 Ki floats, DRAM is
8 Mi floats (32 MiB per array).

**`release-O3`**

| Kernel | scalar | auto | NEON | scalar / NEON |
|---|---|---|---|---|
| sum, L1 | 1.087 | 1.053 | 0.056 | 19.3x |
| sum, DRAM | 1.131 | 1.128 | 0.074 | 15.2x |
| dot, L1 | 1.447 | 1.055 | 0.079 | 18.3x |
| dot, DRAM | 1.503 | 1.129 | 0.138 | 10.9x |
| saxpy, L1 | 0.293 | 0.074 | 0.119 | 2.5x |
| saxpy, DRAM | 0.340 | 0.166 | 0.168 | 2.0x |
| add, L1 | 0.293 | 0.075 | 0.119 | 2.5x |
| add, DRAM | 0.339 | 0.169 | 0.169 | 2.0x |
| find, L1 | 0.385 | 0.384 | 0.059 | 6.5x |
| find, DRAM | 0.379 | 0.379 | 0.070 | 5.4x |

- **Reductions are bound by the dependency chain, not the width.** A scalar float sum costs
  1.09 ns, three cycles, which is the latency of one floating-point add. NEON with four
  accumulators is 19.3 times faster: 4 from the vector width and the rest from four
  independent chains.
- **The auto-vectorizer leaves float reductions scalar at `-O3`** (1.053 ns), as the
  hypothesis said, because reassociating changes the result.
- **It matches or beats the intrinsics on maps.** `saxpy` and `add` auto-vectorize to
  0.074 ns in L1; the hand-written NEON loop is slower there at 0.119 ns.
- **`find` is not auto-vectorized by this compiler** in any variant (0.384 ns); the NEON
  version is 6.5 times faster.
- **Everything does not converge in DRAM.** The maps converge at about 0.17 ns, but `sum`
  is still 15 times faster with NEON at 32 MiB, because the scalar sum is bound by its own
  add latency and never reaches the memory limit.
- **Non-temporal stores gain 4% in DRAM** (`add`: 0.162 ns against 0.169 ns) and nothing in
  L2. In L1 the non-temporal loop is faster than the regular NEON loop (0.074 against
  0.119 ns), which says the regular NEON `add` loop has room left, not that streaming
  stores help in cache.

The `auto` column by variant, L1:

| Kernel | `release-O3` | `-native` | `-novec` | `-fastmath` |
|---|---|---|---|---|
| sum | 1.053 | 1.063 | 1.088 | **0.056** |
| dot | 1.055 | 1.064 | 1.451 | **0.078** |
| saxpy | 0.074 | 0.076 | 0.294 | 0.075 |
| add | 0.075 | 0.075 | 0.293 | 0.075 |
| find | 0.384 | 0.392 | 0.385 | 0.387 |

`-ffast-math` lets the compiler reassociate, and the plain `sum` loop then matches the
hand-written NEON one: 0.056 ns, 19 times faster than the same source at `-O3`.
`-mcpu=native` changes nothing measurable on this machine. `-fno-vectorize` turns the maps
back into the scalar loop.

## What these results do not show

- A second machine. The same suite on Linux x86-64, with 64-byte lines and `perf_event`
  counters, is the next step.
- This machine at full speed. A run on mains power with Low Power Mode off, under `sudo` for
  kperf counters, should replace this page's absolute numbers and settle the open questions
  marked above: the early L2 slope, the store outlier at offset 252, the plain-increment
  result and the pool resource.
- Peak memory bandwidth. The bandwidth case is limited by its scalar loop.
