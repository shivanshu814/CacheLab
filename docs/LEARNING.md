# CacheLab learning guide

This guide teaches everything needed to build CacheLab and to explain its results. It is ordered
so each part builds on the previous one. Every topic follows the same pattern:

1. **Concept**: what the hardware does and why.
2. **Mental model**: the one picture to keep in your head.
3. **Experiment**: what CacheLab measures to show it.
4. **Expected result**: what you should see, and what it would mean if you do not.
5. **Pitfalls**: how the measurement can fool you.
6. **Exercises and self-check**: do these before moving on.

The architecture is in [CACHELAB_DESIGN.md](CACHELAB_DESIGN.md).

Numbers in this guide marked "roughly" are typical published figures for orientation only.
Your own measurements replace them; that is the point of the project.

## Contents

- Part 0: How to use this guide
- Part 1: The machine model
- Part 2: Measuring correctly
- Part 3: Hardware performance counters
- Part 4: Experiment 01, cache hierarchy
- Part 5: Experiment 02, cache-line alignment
- Part 6: Experiment 03, false sharing
- Part 7: Experiment 04, branch prediction
- Part 8: Experiment 05, AoS vs SoA
- Part 9: Experiment 06, allocators
- Part 10: Experiment 07, SIMD
- Part 11: Compiler flags as an experiment
- Part 12: Reading assembly
- Part 13: Writing up results
- Appendix A: Reading list
- Appendix B: Command cheat sheet
- Appendix C: Glossary

---

## Part 0: How to use this guide

```mermaid
flowchart LR
    A["Part 1<br/>machine model"] --> B["Part 2<br/>measuring"]
    B --> C["Part 3<br/>counters"]
    C --> D["Build the harness<br/>milestones M0, M1"]
    D --> E["Parts 4 to 10<br/>one experiment at a time"]
    E --> F["Parts 11 to 13<br/>flags, assembly, write-up"]
```

Suggested pace: Parts 1 to 3 in the first week while setting up the build. Then one experiment
per week: read the part, write the hypothesis in the experiment README **before** running
anything, build it, measure, explain with counters, write up.

The habit that matters most: **predict, then measure, then explain the gap.** A prediction that
turns out wrong is the most valuable thing in this project.

---

## Part 1: The machine model

### 1.1 Why memory is the bottleneck

A modern core can retire several instructions per cycle at 3+ GHz. A load from DRAM takes
roughly 80 to 120 ns, which is several hundred cycles. If every load went to DRAM, the core would
spend almost all its time waiting. Caches exist to hide that gap, and most of this project is
about when they succeed and when they fail.

### 1.2 The memory hierarchy

```mermaid
flowchart TB
    R["Registers<br/>~0 cycles, bytes"] --> L1["L1 data cache<br/>per core, ~3-4 cycles<br/>M1 Pro P-core: 128 KiB"]
    L1 --> L2["L2 cache<br/>per cluster on Apple, per core on most x86<br/>~15-20 cycles, M1 Pro: 12 MiB per P-cluster"]
    L2 --> SLC["System level cache / L3<br/>shared, ~30-50 ns roughly"]
    SLC --> DRAM["DRAM<br/>~80-120 ns roughly, GiBs"]
    DRAM --> SSD["Storage<br/>microseconds and up"]
```

Each level is bigger, slower and shared by more cores than the one above. On Apple Silicon the
L2 is shared by a whole cluster of cores and there is a large System Level Cache (SLC) shared
with the GPU. On typical x86 desktop and server parts, L1 and L2 are private per core and an L3
is shared.

### 1.3 Cache lines

Caches do not move bytes, they move **lines**: fixed-size aligned blocks (64 bytes on almost all
x86; Apple Silicon reports 128 bytes through `hw.cachelinesize`). Reading one byte brings in its
whole line. Consequences:

- **Spatial locality**: reading neighbors of something you just read is nearly free.
- **Wasted bandwidth**: reading one field out of a large struct pays for the whole line.
- **Sharing unit**: coherence between cores also works per line (Part 6).

### 1.4 Associativity, sets and conflict misses

A cache is split into **sets**; an address maps to exactly one set by its middle bits, and each
set holds a few lines (the **ways**). Three kinds of misses (the "3 Cs"):

| Miss | Cause | How to see it |
|---|---|---|
| Compulsory | First touch of a line | Always present; warm-up removes it from timing |
| Capacity | Working set bigger than the cache | Latency step when the working set crosses a cache size |
| Conflict | Too many hot lines map to the same set | Power-of-two strides (for example 4 KiB) are slow even with a small working set |

### 1.5 Hardware prefetchers

The CPU watches access patterns and fetches lines before you ask. Sequential and constant-stride
patterns are predicted well; random pointer chasing is not. This is why a latency benchmark must
use a random permutation: otherwise you are measuring the prefetcher, not the cache.

### 1.6 Virtual memory and the TLB

Programs use virtual addresses. Translating to physical addresses goes through page tables,
cached in the **TLB** (translation lookaside buffer). Pages are 16 KiB on Apple Silicon and
4 KiB on x86-64 Linux by default (with 2 MiB huge pages available). When the working set spans
more pages than the TLB covers, every access may also pay a page-table walk. This shows up in
experiment 01 as an extra step that is not a cache size.

### 1.7 Out-of-order execution and memory-level parallelism

A core does not wait for one load before issuing the next, as long as the next one does not
depend on it. Many misses can be in flight at once (**memory-level parallelism**). So:

- **Dependent loads** (pointer chasing, `i = next[i]`) expose full **latency**.
- **Independent loads** (summing an array) are limited by **bandwidth** and the number of
  outstanding misses.

These are different numbers and experiment 01 measures both.

### 1.8 Pipelines and branches

The core fetches and executes instructions far ahead of the current point. At a conditional
branch it guesses the direction and continues speculatively. A wrong guess throws away that work:
roughly 10 to 20 cycles on modern cores. Predictable branches are almost free; random ones are
expensive (Part 7).

### 1.9 SIMD

One instruction operates on a vector of values: 128-bit NEON on Apple Silicon (4 floats), 256-bit
AVX2 on many x86 CPUs (8 floats). Apple's performance cores have four 128-bit vector pipes, so
the throughput gap to x86 AVX2 is smaller than the width suggests (Part 10).

### 1.10 Apple M1 Pro specifics

| Topic | Apple M1 Pro | Typical x86-64 |
|---|---|---|
| Cores | 8 P + 2 E, different speeds and caches | Usually identical cores (hybrid on newer Intel) |
| L2 | Shared per cluster | Private per core |
| Last level | SLC shared with GPU | L3 shared by cores |
| Line size | 128 B reported | 64 B |
| Page size | 16 KiB | 4 KiB (2 MiB huge) |
| Thread pinning | Not possible, QoS hints only | `sched_setaffinity` |
| Counters | Private kperf framework, root | `perf`, `perf_event_open` |
| Cycle counter from user space | No; 24 MHz system counter only | `rdtsc` (constant rate, not core cycles) |
| SIMD | NEON 128-bit, 4 pipes | SSE/AVX2/AVX-512 |

### Exercises

1. Run `sysctl hw | grep -i cache` and `sysctl hw.perflevel0 hw.perflevel1`. Write down every
   cache size and line size you get.
2. Calculate how many 4-byte ints fit in L1D of a P-core, and in L2.
3. Why does a linked list traversal get slower as the list grows even if each node is small?

### Self-check

- What is the difference between latency and bandwidth, and which access pattern exposes each?
- Why would an array of 1 MiB with a 4 KiB stride behave worse than its size suggests?
- What does the TLB cache, and why do bigger pages help?

---

## Part 2: Measuring correctly

This part is the core of the harness. Read it twice.

### 2.1 What "ns/op" means

`ns_per_op = total_time / n_ops` for a batch of `n` operations. Define "one op" precisely for
each case (one load, one element, one allocation) and write it in the README. Two results are
only comparable if their op means the same thing.

### 2.2 Timers and resolution

On Apple Silicon the user-visible clock runs at 24 MHz: one tick is about 42 ns. A single L1
load is under 1 ns. You cannot time one op; you time millions and divide. The harness calibrates
`n` so that one sample lasts at least 50 ms, which makes clock resolution irrelevant.

Use `clock_gettime_nsec_np(CLOCK_UPTIME_RAW)` on macOS and `clock_gettime(CLOCK_MONOTONIC_RAW)`
on Linux. Never use wall-clock time (`system_clock`), it can jump.

### 2.3 Stopping the compiler from deleting your benchmark

The optimizer removes work whose result is unused, folds constants, and hoists invariant work
out of loops. A benchmark that runs in 0.3 ns/op on a DRAM-sized array has almost certainly been
deleted. Two tools (the same idea as Google Benchmark's):

```cpp
template <class T>
inline void do_not_optimize(T const& value) {
    asm volatile("" : : "r,m"(value) : "memory");
}

inline void clobber_memory() {
    asm volatile("" : : : "memory");
}
```

- `do_not_optimize(x)` tells the compiler "something reads x here", so x must be computed.
- `clobber_memory()` tells it "memory may have been read or written here", so stores before it
  must happen.

Use them on results, not inside the hot loop unless you mean to (they can block optimizations
you actually want to measure, like vectorization).

### 2.4 Warm-up, repetition and statistics

- **Warm-up**: one untimed run to fault in pages, fill caches and train predictors.
- **Repetitions**: 15 samples by default.
- **Median**: robust against the occasional sample hit by an interrupt.
- **Min**: the "best case the hardware can do"; useful but optimistic.
- **MAD** (median absolute deviation) and **CV** (standard deviation / mean): how noisy. If CV is
  above about 3 percent, find out why before trusting the number.

### 2.5 Sources of noise and how to control them

| Source | Control |
|---|---|
| Other apps, browser tabs, IDE indexing | Quit them; run from Terminal |
| Spotlight indexing | `sudo mdutil -a -i off` during long runs, re-enable after |
| Thermal throttling | Short sample gaps, watch for a downward trend across reps |
| Battery and Low Power Mode | Plug in, disable Low Power Mode; recorded in the environment |
| E-core vs P-core scheduling | Set QoS `USER_INTERACTIVE` on macOS |
| ASLR, allocation addresses | Fixed-alignment buffers; repeat across process runs |
| Code alignment | Small changes can move a hot loop across a fetch boundary; be suspicious of 5 percent effects |

### 2.6 Page faults and first touch

`malloc` of a large buffer reserves address space; physical pages are assigned on first write.
If that happens inside the timed region you measure the kernel. Write to every page (one byte
per page is enough) in `setup`.

### 2.7 Reproducibility checklist

Before calling any number a result:

- [ ] Same number (within CV) across three separate process runs
- [ ] Assembly of the hot loop inspected
- [ ] Checksum validated (`--validate`)
- [ ] Environment record complete: machine, OS, power, compiler, flags, git commit
- [ ] Counters agree with the explanation

### Exercises

1. Write an empty loop benchmark and look at its assembly. Is the loop still there? Add
   `do_not_optimize` on the counter and compare.
2. Time a sum over 1 GiB with and without touching pages first. How big is the difference?
3. Run one benchmark 20 times with the browser open and 20 times with it closed. Compare CV.

### Self-check

- Why is the median preferred over the mean here?
- What is the difference between `do_not_optimize` and `clobber_memory`?
- Why must the batch, not the single operation, be timed?

---

## Part 3: Hardware performance counters

### 3.1 What a PMU is

Each core has a Performance Monitoring Unit: a few registers that count events such as cycles,
retired instructions, branch mispredictions and cache misses. They answer **why** something is
slow, where the timer only says **that** it is slow.

### 3.2 Derived metrics you will use constantly

| Metric | Formula | Reading it |
|---|---|---|
| IPC | instructions / cycles | Above 3: core is busy. Below 0.5: mostly waiting, usually memory |
| Cycles per op | cycles / n | Frequency-independent cost |
| Mispredicts per op | branch misses / n | Multiply by about 15 cycles to estimate cost |
| Misses per op | L1D misses / n | 1.0 in a pointer chase out of L1 means every load misses |
| Effective frequency | cycles / ns | Sanity check: should be close to the core's clock |

### 3.3 Counters on macOS (Apple Silicon)

There is no `perf` on macOS. Options:

1. **Instruments** (Xcode) with the CPU Counters template: graphical, good for cross-checking.
2. **kperf / kpc** private frameworks: programmatic access. This is what CacheLab uses.

How the kperf backend works, in outline:

- `dlopen` `/System/Library/PrivateFrameworks/kperf.framework/kperf` and
  `/System/Library/PrivateFrameworks/kperfdata.framework/kperfdata`.
- Use the `kpep_*` functions from kperfdata to open the event database for the current CPU (the
  plist files under `/usr/share/kpep/`), look up events by name, and build a counter
  configuration.
- Use the `kpc_*` functions from kperf to force-acquire the counters, apply the configuration,
  enable counting, and read per-thread counter values before and after the batch.
- Must run as **root** (`sudo`).

The well-known public reference for this is ibireme's `kpc_demo.c`; study it before writing the
backend. Event names come from the plist; list them once and pick the cycles, instructions,
branch, branch-mispredict and L1D-miss events for your core. Write them into the mapping table
in `counters_kperf.cpp`.

Limits to respect: 2 fixed counters (cycles, instructions) plus a small number of configurable
ones, with some events restricted to particular counters. Keep each counter group small.

### 3.4 Counters on Linux

- `perf stat -e cycles,instructions,branch-misses ./cachelab --filter ...` for quick checks.
- `perf_event_open` for the backend: open one event as group leader, others with
  `group_fd = leader`, use `PERF_FORMAT_GROUP` to read all in one `read()`, enable with
  `ioctl(PERF_EVENT_IOC_ENABLE)` around the batch.
- `/proc/sys/kernel/perf_event_paranoid` must be 1 or lower for user-space counting without root.
- `perf record` and `perf annotate` show which instructions are hot.

### 3.5 Multiplexing

If you ask for more events than there are counters, the kernel rotates them and scales the
counts. That is an estimate, not a count. CacheLab avoids it by running each case once per
counter group (see the design doc).

### Exercises

1. Get Instruments CPU Counters working on a trivial loop and read cycles and instructions.
2. Build the kperf backend; verify `cycles / ns` is close to the P-core frequency (roughly
   3.2 GHz on M1 Pro).
3. On Linux (VM or container on real hardware), run `perf stat` on the same binary.

### Self-check

- What does an IPC of 0.2 on a pointer chase tell you?
- Why read counters around the batch rather than per op?
- Why does CacheLab split events into groups?

---

## Part 4: Experiment 01, cache hierarchy

### Concept

Latency of a load depends on which level of the hierarchy holds the line. As the working set
grows past each cache size, the average latency jumps.

### Mental model

```mermaid
xychart-beta
    title "Illustrative latency staircase, not a measurement"
    x-axis ["16K", "64K", "128K", "512K", "2M", "8M", "12M", "32M", "128M", "512M"]
    y-axis "ns per load" 0 --> 120
    line [1, 1, 1.2, 5, 5, 6, 15, 35, 95, 110]
```

Flat in L1, a step into L2, a step into SLC, and a final step to DRAM; TLB misses add a smaller
rise on top.

### Experiment

**Latency**: random pointer chase.

1. Allocate `bytes` of memory as an array of slots, one per cache line (so each step touches a
   new line).
2. Build a random cyclic permutation with **Sattolo's algorithm**, which guarantees a single
   cycle through every slot (a plain shuffle can create short cycles that stay in L1).
3. Time `i = next[i]` for `n` steps. Each load depends on the previous one, so there is no
   overlap and no prefetching.

```cpp
// Sattolo: next[] becomes a uniformly random permutation that is one single
// cycle through every slot, so i = next[i] visits all of them before repeating.
void sattolo(std::span<std::uint32_t> next, std::mt19937_64& rng) {
    std::iota(next.begin(), next.end(), 0u);
    for (std::size_t i = next.size() - 1; i > 0; --i) {
        std::uniform_int_distribution<std::size_t> pick(0, i - 1);  // i - 1, not i
        std::swap(next[i], next[pick(rng)]);
    }
}
```

The only difference from a Fisher-Yates shuffle is `i - 1` instead of `i`. With `i`, the result
is a random permutation that usually splits into several cycles, and a chase that starts in a
small cycle stays in cache. A unit test should walk the chain and assert it visits every slot.

(In the real benchmark the slots are spaced one cache line apart; the index array above is the
idea.)

**Bandwidth**: sequential sum over the same sizes, independent loads, prefetcher-friendly.
Report GB/s as well as ns per element.

**Stride**: sum every `stride` bytes over a fixed large buffer; stride 8 B to 4 KiB. Cost per
access rises until the stride reaches the line size, then flattens (each access is a new line),
and changes again near the page size.

Sweep sizes: powers of two from 4 KiB to 1 GiB, plus extra points around each cache size.

### Expected result

- Steps near 128 KiB (L1D), 12 MiB (L2 of the P-cluster), the SLC size, and DRAM.
- L1D miss counter per op near 0 below 128 KiB and near 1 above.
- IPC very low in the DRAM region.
- Sequential bandwidth stays high much longer than random latency does, because of the
  prefetcher.

If the steps do not line up with the cache sizes, check: was the run on an E-core (64 KiB L1,
4 MiB L2)? Did the permutation have short cycles? Are slots really one line apart?

### Pitfalls

- Using a fixed stride instead of a random chain: the prefetcher hides everything.
- Using `std::shuffle` instead of Sattolo: short cycles fit in cache.
- Not touching pages in setup.
- Running at E-core QoS by accident.

### Exercises

1. Plot latency with x on a log scale. Mark the cache sizes from `sysctl` as vertical lines.
2. Repeat with QoS `BACKGROUND` to land on E-cores. Where do the steps move?
3. Repeat the chase with two independent chains interleaved. How much faster per load is it, and
   why (memory-level parallelism)?
4. On Linux, compare 4 KiB pages with 2 MiB huge pages (`madvise(MADV_HUGEPAGE)`). Which step
   changes?

### Self-check

- Why is the dependent load essential for a latency measurement?
- Why does sequential bandwidth stay high beyond L2?

---

## Part 5: Experiment 02, cache-line alignment

### Concept

An access that fits inside one cache line costs one line lookup. An access that **straddles** two
lines (for example an 8-byte load at offset 124 of a 128-byte line) needs two, and one that
crosses a **page** boundary may also need two translations. `alignas` and struct layout control
this.

### Mental model

```mermaid
flowchart LR
    subgraph L0["line k"]
        A["... bytes 0 to 119 ..."] --> B["120-127"]
    end
    subgraph L1["line k+1"]
        C["0-7"] --> D["... bytes 8 to 127 ..."]
    end
    B -. "8-byte load at offset 124<br/>touches both lines" .- C
```

### Experiment

1. **Offset sweep**: allocate a line-aligned buffer; for offset 0 to 255, run many independent
   8-byte loads (and separately stores) at `base + offset + k * stride`. Plot cycles per access
   against offset. Peaks show where accesses split.
2. **Line size inference**: from the stride sweep in experiment 01 and from where the offset
   peaks repeat, decide whether the effective line is 64 or 128 bytes for loads on this machine.
   Compare with `hw.cachelinesize` and with `std::hardware_destructive_interference_size`.
3. **Struct layout**: a struct with fields ordered badly (padding holes) vs well; arrays of each.
   Measure bytes per element with `sizeof` and time a field scan.
4. **Page crossing**: offsets near the 16 KiB page boundary.

### Expected result

- Misaligned but within one line: little or no penalty on modern cores.
- Line-splitting loads and stores: measurable penalty, larger for stores.
- Page-splitting accesses: larger penalty again.
- Struct reordering reduces `sizeof`, which reduces lines touched per element.

### Pitfalls

- Misaligned access through a `T*` is undefined behavior in C++. Use `std::memcpy` into a local
  (the compiler turns it into a single load) so UBSan stays quiet and the measurement is legal.
- The compiler may vectorize the loop and change the access pattern; check the assembly.

### Exercises

1. Use `offsetof` and `sizeof` to print the layout of a struct with `char, double, char, int`.
   Reorder it to minimize size.
2. Find the smallest offset where a 16-byte load starts to split.

### Self-check

- Why do misaligned accesses within one line cost almost nothing on modern CPUs?
- How would you use `alignas(128)` here, and when is it wasteful?

---

## Part 6: Experiment 03, false sharing

### Concept

Caches stay coherent per **line**, using a protocol in the MESI family (Modified, Exclusive,
Shared, Invalid). To write a line, a core must own it exclusively, which invalidates every other
copy. If two threads write **different variables that live in the same line**, the line bounces
between cores on every write even though no data is actually shared. That is false sharing.

### Mental model

```mermaid
sequenceDiagram
    participant C0 as Core 0 writes a
    participant LINE as Line holding a and b
    participant C1 as Core 1 writes b
    C0->>LINE: request exclusive, write a
    C1->>LINE: request exclusive, invalidates core 0 copy
    LINE-->>C1: line moves to core 1
    C0->>LINE: request exclusive again, invalidates core 1 copy
    LINE-->>C0: line moves back
    Note over C0,C1: every write pays a cross-core transfer
```

### Experiment

1. `T` threads, each incrementing its own `std::atomic<std::uint64_t>` with
   `memory_order_relaxed`, `n` times.
2. Layouts: counters packed (8 bytes apart), padded to 64 bytes, padded to 128 bytes
   (`struct alignas(128) Slot { std::atomic<std::uint64_t> v; };`).
3. Also a non-atomic version where each thread writes through a `volatile` pointer, to show the
   effect is coherence, not the atomic instruction.
4. Thread counts 1 to 8; QoS `USER_INTERACTIVE` (P-cores) and once with mixed P and E cores.
5. Use a start barrier so all threads begin together; time from barrier release to the last
   thread finishing.

### Expected result

- Packed: total throughput gets **worse** as threads are added.
- Padded to 64 bytes: on x86 near-linear scaling. On Apple Silicon, check whether 64 is enough or
  whether 128 is needed; that is one of the interesting findings of this project.
- Padded to 128 bytes: near-linear on both.

### Pitfalls

- Threads that start at different times: use a barrier.
- Thread creation inside the timed region.
- Compiler keeping the non-atomic counter in a register (no memory traffic at all). Check the
  assembly or use `volatile`.

### Exercises

1. Plot throughput vs thread count for each layout.
2. Look up `std::hardware_destructive_interference_size` on Apple clang and on GCC/x86. Does it
   match your measurement?
3. Reproduce a real-world case: an array of per-thread statistics structs, each 24 bytes.

### Self-check

- Why is it called "false" sharing?
- Why does padding fix it, and what does it cost?

---

## Part 7: Experiment 04, branch prediction

### Concept

The branch predictor learns patterns of taken/not-taken per branch (and across recent branch
history). Patterns it can learn cost almost nothing; random outcomes cost a pipeline flush per
mispredict, roughly 10 to 20 cycles.

### Mental model

The classic case:

```cpp
for (int v : data)
    if (v >= 128) sum += v;    // data values 0..255
```

Sorted data: the branch is not-taken for the first half and taken for the second: two long
runs, almost no mispredicts. Shuffled data: 50 percent random, about one mispredict every other
element.

### Experiment

1. **Probability sweep**: generate data where the condition is true with probability p, from 0 to
   100 percent in 5 percent steps, random positions. Plot ns/element and mispredicts/element
   against p.
2. **Sorted vs shuffled** at p = 50 percent.
3. **Pattern period**: a repeating pattern of length P (2, 4, ..., 4096) of random outcomes.
   Find where the predictor stops learning the pattern: that is a rough measure of its history
   capacity.
4. **Branchless**: `sum += (v >= 128) ? v : 0;` or `sum += v & -(v >= 128);`. Check the
   assembly shows `csel` (arm64) or `cmov` (x86) and no branch.

### Expected result

- Branchy: a hump peaking at p = 50 percent, near zero cost at 0 and 100 percent.
- Branchless: flat, a bit slower than the branchy version at 0 and 100 percent.
- Mispredicts per element track the time curve closely.

### Pitfalls

- At `-O3` the compiler may already turn the branch into `csel` or vectorize the whole loop, so
  the "branchy" version has no branch. Check the assembly; if needed, compile that case with
  `-O1`, or use `[[likely]]` / an opaque function to keep the branch. Record exactly what you did.
- The predictor also learns from the warm-up run if the data is identical; for the "random"
  case that is fine only if the array is far larger than the predictor can memorize.

### Exercises

1. Compute expected time from counters: `base + mispredicts_per_elem * penalty`. Solve for the
   penalty in cycles.
2. Implement a binary search, branchy and branchless; compare on arrays that fit in L1 and in
   DRAM. Which effect wins in DRAM, and why?

### Self-check

- Why is a sorted input faster even though the work is identical?
- When is branchless code slower than branchy code?

---

## Part 8: Experiment 05, AoS vs SoA

### Concept

**Array of Structures** (AoS) stores each object's fields together. **Structure of Arrays** (SoA)
stores each field in its own array. Which is faster depends on which fields a loop touches.

```cpp
struct ParticleAoS { float x, y, z, vx, vy, vz, mass, charge; };  // 32 bytes
std::vector<ParticleAoS> aos;

struct ParticlesSoA {
    std::vector<float> x, y, z, vx, vy, vz, mass, charge;
};
```

### Mental model

```mermaid
flowchart TB
    subgraph AOS["AoS: one cache line holds 4 whole particles"]
        A1["x y z vx vy vz m q | x y z vx vy vz m q | ..."]
    end
    subgraph SOA["SoA: one cache line holds 32 x values"]
        S1["x x x x x x x x x x x x ..."]
        S2["y y y y y y y y y y y y ..."]
    end
```

If a loop only reads `x`, AoS loads 32 bytes per particle to use 4: 12.5 percent of the
bandwidth is useful. SoA uses 100 percent and the loop is trivially vectorizable.

### Experiment

1. Kernels: touch 1 field (`sum of x`), 3 fields (`x += vx * dt` for x, y, z), all 8 fields.
2. Layouts: AoS, SoA, and **AoSoA** (blocks of 8 or 16 particles stored SoA inside each block).
3. Sizes: in L1, in L2, in DRAM.
4. Counters: cycles, instructions, L1D misses per particle.

### Expected result

- 1 field, DRAM-sized: SoA several times faster (bandwidth ratio).
- All fields: roughly equal; AoS may win slightly.
- In L1: the gap is mostly about vectorization, not memory.
- AoSoA close to SoA for streaming, better when fields are used together.

### Exercises

1. Calculate the useful-bytes ratio for each kernel and layout and compare with measured speedup.
2. Look at the assembly of the AoS 3-field kernel. Did it vectorize? With what shuffles?

### Self-check

- Why does SoA help SIMD?
- Give a workload where AoS is the right choice.

---

## Part 9: Experiment 06, allocators

### Concept

`malloc`/`new` are general-purpose: thread-safe, size-class based, and they must handle any
pattern. Specialized allocators trade generality for speed and, often more important,
**locality**: where objects end up in memory decides how cache-friendly later traversals are.

| Allocator | Idea | Trade-off |
|---|---|---|
| System malloc (macOS libmalloc, glibc ptmalloc) | Size classes, per-thread caches | General, decent |
| mimalloc, jemalloc | Better per-thread caching, less fragmentation | Extra dependency |
| Bump / arena (`std::pmr::monotonic_buffer_resource`) | Pointer increment; free all at once | No individual free |
| Pool (`std::pmr::unsynchronized_pool_resource`, fixed-size free list) | Fast reuse of equal-size blocks | One size per pool |

### Experiment

1. **Alloc/free throughput**: allocate and free objects of 16 B to 4 KiB in patterns: LIFO,
   FIFO, random order.
2. **Locality after churn**: build a linked list of 1M nodes, (a) freshly allocated in order,
   (b) after random alloc/free churn, (c) from an arena. Time traversal. The traversal time
   difference is a cache effect caused by the allocator.
3. **Multithreaded**: T threads each allocating and freeing; then producer/consumer where one
   thread allocates and another frees.
4. Link mimalloc and jemalloc as separate targets (via package manager or FetchContent) rather
   than `DYLD_INSERT_LIBRARIES`, so the setup is reproducible.

### Expected result

- Arena allocation is a few ns or less per object; malloc is tens of ns.
- Traversal after churn is much slower than fresh or arena, with many more L1D misses per node.
- Cross-thread free is the slowest pattern for most allocators.

### Pitfalls

- Allocation done in setup by accident (this experiment is the one place allocation belongs in
  the timed region).
- The compiler can elide `new`/`delete` pairs entirely (allowed since C++14). Use
  `do_not_optimize` on the pointer.

### Exercises

1. Write a 50-line bump allocator and a fixed-size pool. Benchmark them against `std::pmr`.
2. Explain the traversal results using the L1D miss counter.

### Self-check

- Why can a faster allocator make the *rest* of the program faster?
- When is an arena the wrong choice?

---

## Part 10: Experiment 07, SIMD

### Concept

SIMD processes several elements per instruction. Three ways to get it:

1. **Auto-vectorization**: the compiler does it from plain loops (`-O2`/`-O3`), if it can prove
   it is safe.
2. **Intrinsics**: `<arm_neon.h>` (`vld1q_f32`, `vfmaq_f32`, `vaddvq_f32`) on arm64;
   `<immintrin.h>` (`_mm256_loadu_ps`, `_mm256_fmadd_ps`) on x86.
3. **Libraries**: e.g. Highway, xsimd, or `std::experimental::simd` where available.

### Mental model

Speedup is capped by the smaller of: vector width times number of vector units, and memory
bandwidth. In L1 SIMD shines; in DRAM a scalar loop that is already bandwidth-bound gains
little.

### Experiment

Kernels: float sum, dot product, saxpy (`y = a*x + y`), find first element above a threshold.

Versions per kernel:

| Version | How |
|---|---|
| scalar | `release-O3-novec` build |
| auto | `release-O3` and `release-O3-native` builds |
| auto + fast-math | `release-O3-fastmath` build |
| intrinsics | NEON on arm64, AVX2 on x86, selected with `#if defined(__ARM_NEON)` / `__AVX2__` |
| intrinsics, multiple accumulators | 4 independent vector sums to hide FMA latency |

Sizes: fits in L1, fits in L2, DRAM.

### Expected result

- **Float sum does not auto-vectorize without fast-math**: FP addition is not associative, so
  reordering changes the result and the compiler will not do it. This is one of the most
  instructive results in the project.
- Dot product with one accumulator is limited by FMA latency (dependency chain); 4 accumulators
  approach throughput.
- Large speedups in L1, convergence toward bandwidth in DRAM.
- Find-first is hard to auto-vectorize (early exit); intrinsics win clearly.

### Pitfalls

- Comparing fast-math results without checking the numerical error. Report the relative error.
- Unaligned tails: handle the remainder loop and test sizes that are not multiples of the vector
  width.

### Exercises

1. Use `-Rpass=loop-vectorize -Rpass-missed=loop-vectorize` (clang) to see why a loop did or did
   not vectorize.
2. Write the NEON dot product with 1, 2, 4 and 8 accumulators. Where does it stop improving?
3. Compute the theoretical peak FLOP/s for one P-core and compare with your best kernel.

### Self-check

- Why does `-ffast-math` enable vectorization of a reduction?
- Why does SIMD help less for DRAM-sized arrays?

---

## Part 11: Compiler flags as an experiment

| Flag | Effect | Where it shows |
|---|---|---|
| `-O0` | No optimization; every variable in memory | Never benchmark; shows why `-O0` numbers are meaningless |
| `-O2` | Most optimizations; clang also vectorizes at `-O2` | Baseline |
| `-O3` | More aggressive inlining and unrolling | Usually small differences from `-O2` |
| `-mcpu=native` / `-march=native` | Use every instruction the local CPU supports | 07 on x86 (AVX2/AVX-512) |
| `-fno-vectorize -fno-slp-vectorize` | Disable loop and straight-line vectorization | Scalar control in 07 |
| `-ffast-math` | Allow FP reassociation, assume no NaN/Inf | 07 reductions |
| `-flto` | Link-time optimization across files | 06 (allocator calls) |
| `-fno-omit-frame-pointer` | Keep frame pointers | Profiling only; tiny cost |

Rule: change one flag at a time, and record the full flag string in results (the build does this
automatically).

---

## Part 12: Reading assembly

You do not need to write assembly; you need to read a hot loop and answer three questions: is the
work still there, is it vectorized, are there branches.

Tools:

- `objdump -d --no-show-raw-insn build/release-O3/experiments/...` (or `otool -tvV` on macOS)
- `clang++ -O3 -S -o - file.cpp` for one file
- Compiler Explorer (godbolt.org) for quick experiments
- `scripts/dump_asm.sh <binary> <symbol>` in this repo

arm64 instructions you will see most:

| Instruction | Meaning |
|---|---|
| `ldr`, `ldp` | Load one register, load a pair |
| `str`, `stp` | Store one, store a pair |
| `add`, `subs`, `cmp` | Arithmetic and compare (sets flags) |
| `b.ne`, `b.lt`, `cbz`, `cbnz` | Conditional branches |
| `csel`, `csinc` | Conditional select: branchless |
| `ldr q0`, `ld1 {v0.4s}` | 128-bit vector load |
| `fadd v0.4s`, `fmla v0.4s` | Vector add, vector fused multiply-add |
| `faddp`, `addv` | Horizontal (across-lane) reductions |
| `ldadd` | Atomic add (LSE atomics) |

x86-64 equivalents: `mov`, `add`, `cmp`, `jne`, `cmovl`, `vmovups ymm`, `vfmadd231ps`,
`lock xadd`.

### Exercise

Open the hot loop for each experiment and annotate it in the experiment README: which
instructions are the loads, the work, the loop control.

---

## Part 13: Writing up results

Each `experiments/NN_name/README.md`:

```markdown
# NN: Title

## Hypothesis
Written before running. One paragraph, with a numeric prediction.

## Method
What one op is, sizes swept, layouts compared, threads, flag variant, counter groups.

## Results
Chart (docs/img/...) and a table of key points: ns/op median, CV, counters per op.
Machine: from the env record.

## Explanation
Why, backed by counters. Where the prediction was wrong, and why.

## Reproduce
Exact commands.
```

Good write-ups show the chart, quote the counters, and admit surprises. A result that disagreed
with the hypothesis and was then explained is the best kind.

---

## Appendix A: Reading list

Ordered by when you need them.

| When | Resource | Why |
|---|---|---|
| Part 1 | Ulrich Drepper, "What Every Programmer Should Know About Memory" (2007) | The classic on caches, TLB, NUMA; some numbers dated, concepts not |
| Part 1 | Bryant and O'Hallaron, "Computer Systems: A Programmer's Perspective", chapters 5 and 6 | Optimizing programs and the memory hierarchy, with exercises |
| Part 1 | Scott Meyers, "CPU Caches and Why You Care" (talk) | One-hour intuition builder |
| Part 2 | Chandler Carruth, "Tuning C++: Benchmarks, and CPUs, and Compilers! Oh My!" (CppCon 2015) | Origin of `do_not_optimize` / `clobber` style |
| Part 2 to 3 | Denis Bakhvalov, "Performance Analysis and Tuning on Modern CPUs" (free book) | Counters, methodology, top-down analysis |
| All parts | Sergey Slotin, "Algorithms for Modern Hardware" (en.algorithmica.org/hpc) | Many of these experiments, worked through with code |
| Part 3 | ibireme, `kpc_demo.c` | Reference for Apple kperf counters |
| Part 1, 7, 10 | Dougall Johnson, Apple Firestorm microarchitecture notes | Apple P-core details: pipes, latencies |
| Part 1, 7 | Agner Fog, optimization manuals and microarchitecture guide | Deep x86 reference |
| Part 8 | Mike Acton, "Data-Oriented Design and C++" (CppCon 2014) | Why layout matters |
| Part 6 | Fedor Pikus, talks on concurrency and performance (CppCon) | Atomics, false sharing in practice |
| Part 10 | Arm NEON intrinsics reference; Intel Intrinsics Guide | Intrinsic lookup |

---

## Appendix B: Command cheat sheet

```bash
# machine facts (macOS)
sysctl machdep.cpu.brand_string hw.ncpu hw.cachelinesize hw.pagesize
sysctl hw.perflevel0 hw.perflevel1        # P-cluster and E-cluster caches
pmset -g batt                             # on AC or battery

# build every variant
cmake --preset release-O3 && cmake --build --preset release-O3

# run one experiment with counters (kperf needs root)
sudo ./build/release-O3/experiments/01_cache_hierarchy/cachelab_01 \
    --counters l1d --reps 15 --out results/

# assembly
otool -tvV build/release-O3/experiments/04_branch_prediction/cachelab_04 | less
clang++ -O3 -std=c++20 -S -o - experiments/07_simd/bench.cpp | less

# vectorization report (clang)
clang++ -O3 -Rpass=loop-vectorize -Rpass-missed=loop-vectorize -c file.cpp

# Linux
perf stat -e cycles,instructions,branch-misses,L1-dcache-load-misses ./cachelab_04
perf record -g ./cachelab_01 && perf annotate
```

(Binary names and flags above follow the design doc; adjust once the CLI exists.)

---

## Appendix C: Glossary

| Term | Meaning |
|---|---|
| Cache line | Unit of transfer between cache levels (64 B on x86, 128 B reported on Apple Silicon) |
| Working set | Memory a loop touches repeatedly |
| Latency | Time for one dependent access |
| Bandwidth | Bytes per second for many independent accesses |
| MLP | Memory-level parallelism: misses in flight at once |
| Prefetcher | Hardware that fetches predicted lines early |
| TLB | Cache of virtual-to-physical page translations |
| Set associativity | Number of lines (ways) one set can hold |
| MESI | Coherence protocol states: Modified, Exclusive, Shared, Invalid |
| False sharing | Different variables in one line written by different cores |
| Branch mispredict | Wrong speculative guess; pipeline is flushed |
| IPC | Instructions per cycle |
| PMU | Performance Monitoring Unit, the counter hardware |
| Multiplexing | Time-sharing too few counters across many events |
| AoS / SoA / AoSoA | Layouts: array of structs, struct of arrays, blocked hybrid |
| Arena / bump allocator | Allocate by moving a pointer; free everything at once |
| SIMD | Single instruction, multiple data |
| FMA | Fused multiply-add, `a * b + c` in one instruction and one rounding |
| QoS class | macOS hint for scheduling priority and core type |
| Sattolo's algorithm | Shuffle that yields a single cycle; used for pointer chasing |
