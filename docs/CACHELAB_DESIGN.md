# CacheLab design

CacheLab is a set of reproducible experiments that show how hardware shapes software: the cache
hierarchy, cache-line alignment, false sharing, branch prediction, AoS vs SoA layout, memory
allocators and SIMD. Every result is reported as **ns/op**, next to **hardware counters**
(cycles, instructions, branch misses, cache misses), the **compiler and flags** that built it,
and the **machine** it ran on. A result without that context is not a result.

The concepts behind each experiment are in [LEARNING.md](LEARNING.md). Measured numbers will go
in [BENCHMARKS.md](BENCHMARKS.md) and raw data in `results/`.

## Goals and non-goals

Goals:

- **Reproducible.** One command builds every flag variant, runs every experiment and writes
  self-describing results. Someone else on a different machine can run the same command and
  compare.
- **Explainable.** Every experiment has a hypothesis written before it is run, a counter that
  confirms or refutes the explanation, and a short write-up.
- **Honest.** Medians and spread, not best-of-one. Warm-up, repetitions, noise checks, and the
  generated assembly checked so the compiler did not delete the work.
- **Two platforms.** Primary: macOS on Apple Silicon (the development machine, an M1 Pro).
  Secondary: Linux on x86-64 (a cloud VM or spare box), where `perf` and AVX2 give a second
  data point.

Non-goals:

- Not a general benchmarking library. The harness does only what these experiments need.
- Not a GUI. Plots are PNG/SVG files produced by a script.
- No Windows support.

## Development machine

Read with `sysctl` on the M1 Pro this project starts on:

| Property                        | Value                                                                   |
| ------------------------------- | ----------------------------------------------------------------------- |
| CPU                             | Apple M1 Pro, 8 performance (Firestorm) + 2 efficiency (Icestorm) cores |
| L1 data cache                   | 128 KiB per P-core, 64 KiB per E-core                                   |
| L2 cache                        | 12 MiB shared per P-cluster, 4 MiB for the E-cluster                    |
| System level cache              | shared by CPU and GPU, sits before DRAM                                 |
| Cache line (`hw.cachelinesize`) | 128 bytes reported; experiment 2 and 3 verify what matters in practice  |
| Page size                       | 16 KiB (x86-64 Linux uses 4 KiB)                                        |
| Memory                          | 32 GiB LPDDR5 unified memory                                            |
| Compiler                        | Apple clang 21                                                          |

These values are collected automatically at run time (see "Environment capture"), never typed by
hand into results.

## Shape

```mermaid
flowchart TB
    subgraph BUILD["Build: CMake presets, one build dir per flag variant"]
        P1["release-O2"]
        P2["release-O3"]
        P3["release-O3-native"]
        P4["release-O3-novec"]
        P5["release-O3-fastmath"]
    end

    subgraph CORE["libcachelab: the harness"]
        REG["Registry<br/>experiments self-register"]
        RUN["Runner<br/>warm-up, calibrate, repeat"]
        TMR["Timer<br/>monotonic ns clock"]
        CTR["Counters<br/>kperf / perf_event / null"]
        ENV["Environment<br/>CPU, caches, OS, compiler, flags, git"]
        STA["Stats<br/>median, min, MAD, CV"]
        OUT["Reporter<br/>JSON Lines + console table"]
        AFF["Placement<br/>QoS on macOS, affinity on Linux"]
    end

    subgraph EXP["experiments/"]
        E1["01 cache hierarchy"]
        E2["02 line alignment"]
        E3["03 false sharing"]
        E4["04 branch prediction"]
        E5["05 AoS vs SoA"]
        E6["06 allocators"]
        E7["07 SIMD"]
    end

    subgraph TOOLS["scripts/"]
        RA["run_all.sh<br/>every variant, every experiment"]
        PL["plot.py<br/>charts per experiment"]
        CMP["compare.py<br/>machine vs machine, flags vs flags"]
        ASM["dump_asm.sh<br/>disassemble hot loops"]
    end

    BUILD --> EXP
    EXP --> REG
    REG --> RUN
    RUN --> TMR
    RUN --> CTR
    RUN --> AFF
    RUN --> STA
    ENV --> OUT
    STA --> OUT
    OUT --> RES[("results/machine/date/*.jsonl")]
    RA --> BUILD
    RES --> PL
    RES --> CMP
    PL --> DOCS["docs/BENCHMARKS.md + experiment READMEs"]
    CMP --> DOCS
```

Three layers:

1. **Harness** (`libcachelab`): timing, counters, statistics, environment capture, output. Knows

   nothing about caches or SIMD.

2. **Experiments**: one directory each, a few small benchmark functions plus a README with the

   hypothesis and the write-up. Each links against the harness and becomes one binary.

3. **Tooling**: shell and Python scripts that build every flag variant, run everything, and turn

   JSON into charts and tables.

## Repository layout

```
cachelab/
  CMakeLists.txt
  CMakePresets.json            one preset per flag variant
  cmake/
    BuildInfo.cmake            writes build_info.hpp: compiler, flags, git sha
  include/cachelab/
    bench.hpp                  public API: Registry, State, CACHELAB_BENCH
    clobber.hpp                do_not_optimize, clobber_memory
    timer.hpp
    counters.hpp               CounterBackend interface + CounterSet
    stats.hpp
    env.hpp
    placement.hpp              thread placement and QoS
    memory.hpp                 aligned buffers, page touching, huge pages on Linux
    random.hpp                 seeded RNG, Sattolo permutation
  src/
    runner.cpp
    timer.cpp
    stats.cpp
    report_json.cpp
    report_console.cpp
    cli.cpp                    --filter, --reps, --min-time, --counters, --out
    counters_kperf.cpp         macOS, Apple private kperf framework, needs sudo
    counters_perf.cpp          Linux, perf_event_open
    counters_null.cpp          fallback: timing only
    env_macos.cpp              sysctl
    env_linux.cpp              /sys/devices/system/cpu, /proc/cpuinfo
  experiments/
    01_cache_hierarchy/        bench.cpp, README.md
    02_line_alignment/
    03_false_sharing/
    04_branch_prediction/
    05_aos_soa/
    06_allocators/
    07_simd/
  tests/                       GoogleTest: stats, permutation, parsing
  scripts/
    run_all.sh
    dump_asm.sh
    plot.py
    compare.py
  results/
    <machine-id>/<yyyy-mm-dd>/<variant>/<experiment>.jsonl
  docs/
    CACHELAB_DESIGN.md         this file
    LEARNING.md
    BENCHMARKS.md
    img/                       generated charts
```

## The harness

### Benchmark API

An experiment registers cases. A case has a name, parameters (for a sweep), an optional setup
that runs outside the timed region, and a body that performs `n` operations and is timed as a
whole.

```cpp
#include <cachelab/bench.hpp>

// Pointer chase over a buffer of `bytes`; one op = one dependent load.
CACHELAB_BENCH("cache/latency/random")
    .sweep("bytes", cachelab::pow2_range(4_KiB, 1_GiB))
    .setup([](cachelab::State& s) {
        s.fixture<ChaseBuffer>(s.param("bytes"), /*seed=*/42);
    })
    .run([](cachelab::State& s, std::uint64_t n) {
        auto& buf = s.fixture<ChaseBuffer>();
        std::uint32_t i = 0;
        for (std::uint64_t k = 0; k < n; ++k) i = buf.next[i];
        cachelab::do_not_optimize(i);
    });
```

Why a small custom harness rather than Google Benchmark:

- Counter integration on macOS needs the kperf framework; Google Benchmark's counter support is
  Linux-only (libpfm).
- The output schema must carry machine, flags and counters together; owning the reporter makes
  that trivial.
- Writing the timing loop yourself is part of the learning: you meet every measurement pitfall
  first-hand.

Google Benchmark or nanobench can still be used later to cross-check one experiment.

### Run lifecycle

```mermaid
sequenceDiagram
    participant CLI
    participant Runner
    participant Case
    participant Counters
    participant Timer
    participant Reporter

    CLI->>Runner: filter, reps, min_time, counter group
    Runner->>Reporter: environment record (once)
    loop each case and each sweep point
        Runner->>Case: setup (untimed)
        Runner->>Case: warm-up run (untimed)
        Runner->>Runner: calibrate n so one sample takes >= min_time
        loop reps times
            Runner->>Counters: start
            Runner->>Timer: t0
            Runner->>Case: run(n)
            Runner->>Timer: t1
            Runner->>Counters: stop and read
            Runner->>Runner: store (t1 - t0) / n and counters / n
        end
        Runner->>Runner: median, min, MAD, CV
        Runner->>Reporter: result record
        Runner->>Case: teardown
    end
```

Rules the runner enforces:

- **Batching.** The clock is read only around the whole batch of `n` ops, never per op. On Apple
  Silicon the system counter ticks at 24 MHz (about 42 ns per tick), so a single op cannot be
  timed directly.
- **Calibration.** `n` doubles until one sample takes at least `min_time` (default 50 ms), so
  timer resolution and counter read cost are under 0.1 percent of the sample.
- **Repetitions.** Default 15 samples. Report the median; keep min and MAD for spread.
- **Noise gate.** If the robust coefficient of variation (1.4826 x MAD / median) is above a
  threshold (default 3 percent), the result is flagged `noisy: true` rather than silently
  reported. The classic CV is reported too, but it is not the gate: one OS interrupt in fifteen
  samples can push it past 3 percent while the median and MAD do not move.
- **Setup isolation.** Allocation, initialization and page faulting happen in `setup`, never in
  the timed region (unless the experiment is about allocation, as in 06).

### Timing

| Platform | Clock                                     | Notes                          |
| -------- | ----------------------------------------- | ------------------------------ |
| macOS    | `clock_gettime_nsec_np(CLOCK_UPTIME_RAW)` | Monotonic, not adjusted by NTP |
| Linux    | `clock_gettime(CLOCK_MONOTONIC_RAW)`      | Same idea                      |

Cycles come from the counter backend (fixed cycle counter), not from the clock, because the CPU
frequency changes under load and temperature.

### Counters

```mermaid
classDiagram
    class CounterBackend {
        <<interface>>
        +available() bool
        +configure(CounterGroup) bool
        +start()
        +stop()
        +read() CounterValues
        +name() string
    }
    class KperfBackend {
        macOS arm64
        loads kperf and kperfdata frameworks
        needs root
    }
    class PerfEventBackend {
        Linux
        perf_event_open, grouped read
        needs perf_event_paranoid <= 1
    }
    class NullBackend {
        timing only
    }
    CounterBackend <|-- KperfBackend
    CounterBackend <|-- PerfEventBackend
    CounterBackend <|-- NullBackend
```

The PMU has few programmable counters (Apple Silicon: 2 fixed plus 8 configurable, and some
events only work on certain counters). Asking for too many events at once makes the kernel
multiplex them, which turns counts into estimates. CacheLab therefore runs a case once per
**counter group** and never asks for more than the hardware can count at once:

| Group    | Events                                                               | Used by         |
| -------- | -------------------------------------------------------------------- | --------------- |
| `core`   | cycles, instructions                                                 | all (gives IPC) |
| `branch` | cycles, instructions, branches, branch mispredictions                | 04              |
| `l1d`    | cycles, L1D load misses, L1D TLB misses                              | 01, 02, 05      |
| `llc`    | cycles, last-level / L2 misses                                       | 01, 06          |
| `mem`    | cycles, load/store counts, cache-line ownership events where exposed | 03              |

Event names differ per CPU. On macOS they come from the plist database under `/usr/share/kpep/`
for the running core; on Linux from the generic `PERF_TYPE_HARDWARE` and `PERF_TYPE_HW_CACHE`
events. The mapping lives in one table per backend so experiments only say `CounterGroup::branch`.

If counters are unavailable (no root on macOS, restricted `perf_event_paranoid` on Linux), the
run continues with the null backend and the result records `counters: "unavailable"`.

### Thread placement

| Platform              | What is possible                                    | What CacheLab does                                                                                                                                                      |
| --------------------- | --------------------------------------------------- | ----------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| macOS (Apple Silicon) | No core pinning API. Only quality-of-service hints. | Sets `QOS_CLASS_USER_INTERACTIVE` so threads prefer P-cores. Records which cluster is likely in use. Experiment 3 also runs with `QOS_CLASS_BACKGROUND` to see E-cores. |
| Linux                 | `pthread_setaffinity_np`, `sched_setaffinity`       | Pins each thread to a chosen core; experiment 3 sweeps same-core, SMT siblings, same socket, cross socket where available.                                              |

### Environment capture

Every output file starts with one environment record. Nothing is typed by hand.

| Field                    | macOS source                                            | Linux source                                |
| ------------------------ | ------------------------------------------------------- | ------------------------------------------- |
| CPU model, core counts   | `sysctl machdep.cpu.brand_string`, `hw.perflevel*`      | `/proc/cpuinfo`, `lscpu`                    |
| Cache sizes, line size   | `sysctl hw.perflevel0.l1dcachesize`, `hw.cachelinesize` | `/sys/devices/system/cpu/cpu0/cache/index*` |
| Page size                | `sysconf(_SC_PAGESIZE)`                                 | same                                        |
| OS version               | `sysctl kern.osproductversion`                          | `uname -r`                                  |
| Power state              | `pmset -g batt` (on AC or battery), Low Power Mode      | `scaling_governor`                          |
| Compiler, version, flags | `build_info.hpp` generated by CMake                     | same                                        |
| Git commit, dirty flag   | `build_info.hpp`                                        | same                                        |
| Counter backend          | runtime                                                 | runtime                                     |

### Result schema

One JSON object per line. First line is the environment, then one line per case and sweep point.

```json
{"type":"env","machine_id":"m1pro-32g","cpu":"Apple M1 Pro","p_cores":8,"e_cores":2,
 "l1d_bytes":131072,"l2_bytes":12582912,"line_bytes":128,"page_bytes":16384,
 "os":"macOS 27.0","power":"ac","compiler":"AppleClang 21.0.0",
 "flags":"-O3 -mcpu=native","variant":"release-O3-native","git":"a1b2c3d","dirty":false,
 "counters":"kperf","timestamp":"2026-12-10T10:30:00Z"}
{"type":"result","experiment":"01_cache_hierarchy","case":"cache/latency/random",
 "params":{"bytes":262144},"n":40000000,"reps":15,
 "ns_per_op":{"median":1.31,"min":1.29,"max":1.40,"mad":0.01},"cv":0.02,"rcv":0.011,"noisy":false,
 "counters_per_op":{"cycles":4.1,"instructions":2.0,"l1d_miss_ld":0.99},
 "ipc":0.49}
```

(The numbers above only show the shape; they are not measurements.)

## Build and flag variants

The same source is built several times so the effect of compiler flags is an experiment in
itself, not an accident.

| Preset                | Flags                                               | What it shows                          |
| --------------------- | --------------------------------------------------- | -------------------------------------- |
| `debug`               | `-O0 -g` + ASan/UBSan                               | Correctness only, never benchmarked    |
| `release-O2`          | `-O2`                                               | Typical distro build                   |
| `release-O3`          | `-O3`                                               | Default baseline for results           |
| `release-O3-native`   | `-O3 -mcpu=native` (arm64) or `-march=native` (x86) | Full use of the local ISA              |
| `release-O3-novec`    | `-O3 -fno-vectorize -fno-slp-vectorize`             | Removes auto-vectorization (07)        |
| `release-O3-fastmath` | `-O3 -ffast-math`                                   | Lets the compiler reorder FP math (07) |
| `release-O3-lto`      | `-O3 -flto`                                         | Cross-file inlining (06)               |

All variants keep `-g` and `-fno-omit-frame-pointer` so profilers and `dump_asm.sh` can map
instructions back to source. `build_info.hpp` records the exact flags string.

```mermaid
flowchart LR
    SRC["same source"] --> V1["build/release-O2"]
    SRC --> V2["build/release-O3"]
    SRC --> V3["build/release-O3-native"]
    SRC --> V4["build/release-O3-novec"]
    SRC --> V5["build/release-O3-fastmath"]
    V1 --> R["run_all.sh"]
    V2 --> R
    V3 --> R
    V4 --> R
    V5 --> R
    R --> J[("results/*.jsonl")]
    J --> C["compare.py: variant vs variant"]
```

## Experiments

Each experiment directory holds `bench.cpp` and a `README.md` with five sections: **Hypothesis**,
**Method**, **Results** (chart plus table), **Explanation** (backed by counters), **Reproduce**
(exact command).

| #   | Experiment        | Main cases                                                                                                                    | Sweep                                                        | Key counters                              | Expected shape                                                       |
| --- | ----------------- | ----------------------------------------------------------------------------------------------------------------------------- | ------------------------------------------------------------ | ----------------------------------------- | -------------------------------------------------------------------- |
| 01  | Cache hierarchy   | random pointer chase (latency), sequential read (bandwidth), strided read                                                     | working set 4 KiB to 1 GiB; stride 8 B to 4 KiB              | cycles, L1D misses, L2 misses, TLB misses | latency staircase with steps at L1, L2, SLC, DRAM                    |
| 02  | Line alignment    | loads/stores that split a cache line or page; struct field alignment; stride to infer line size                               | offset 0 to 255 bytes                                        | cycles, L1D misses                        | penalty only when an access crosses a line (or page) boundary        |
| 03  | False sharing     | N threads increment their own counter; counters packed vs padded to 64 and 128 bytes                                          | threads 1 to 8; padding 8, 64, 128                           | cycles, instructions                      | packed scales badly; padded scales near linear                       |
| 04  | Branch prediction | sum with a condition over sorted vs shuffled data; branchless version; periodic patterns                                      | taken probability 0 to 100 percent; pattern period 2 to 4096 | branches, branch misses                   | cost peaks at 50 percent random; branchless is flat                  |
| 05  | AoS vs SoA        | particle update touching 1, 2 or all fields; AoSoA blocks                                                                     | element count; fields touched                                | cycles, L1D misses, instructions          | SoA wins when few fields are touched and enables SIMD                |
| 06  | Allocators        | malloc/free churn; std::pmr monotonic and pool; bump arena; mimalloc/jemalloc via linking; list traversal after fragmentation | object size; thread count                                    | cycles, L1D misses                        | arenas fastest to allocate; locality after churn dominates traversal |
| 07  | SIMD              | sum, dot product, saxpy, find-first: scalar, auto-vectorized, intrinsics (NEON / AVX2)                                        | array size (in L1, L2, DRAM); flag variant                   | cycles, instructions                      | large speedup in cache, bandwidth-bound in DRAM                      |

```mermaid
flowchart LR
    E1["01 cache hierarchy<br/>the foundation"] --> E2["02 alignment"]
    E1 --> E3["03 false sharing"]
    E1 --> E5["05 AoS vs SoA"]
    E4["04 branch prediction"] --> E7["07 SIMD"]
    E5 --> E7
    E1 --> E6["06 allocators"]
    E5 --> E6
```

Experiment 01 comes first: every later explanation refers back to its latency staircase.

## Correctness of measurements

Microbenchmarks lie easily. Each of these is a check in code or in the checklist:

| Trap                                                  | Defense                                                                                                                          |
| ----------------------------------------------------- | -------------------------------------------------------------------------------------------------------------------------------- |
| Compiler deletes the work                             | `do_not_optimize` (empty `asm volatile` with a register or memory constraint) on the result; inspect assembly with `dump_asm.sh` |
| Compiler hoists or vectorizes something it should not | Check assembly; use the `novec` variant as a control                                                                             |
| Hardware prefetcher hides latency                     | Random permutation built with Sattolo's algorithm (one single cycle), not a stride                                               |
| Page faults in the timed region                       | Touch every page in `setup`                                                                                                      |
| Cold caches on first sample                           | Untimed warm-up run                                                                                                              |
| Frequency scaling, thermal throttling                 | Long enough samples, medians, CV gate; record power state; let the machine cool between long runs                                |
| Other processes                                       | Close apps, disable Spotlight indexing during runs, run from a terminal not an IDE                                               |
| Different random data per run                         | Fixed seeds, recorded in params                                                                                                  |
| Mixed E-core / P-core runs                            | QoS class on macOS, pinning on Linux; record it                                                                                  |
| Counter multiplexing                                  | Small counter groups, one group per run                                                                                          |

## Testing

- **Unit tests** (GoogleTest) for the parts that can be wrong silently: statistics (median, MAD),
  Sattolo permutation is a single cycle covering every slot, aligned allocation really is
  aligned, CLI parsing.
- **Self-check mode** (`--validate`): each case can compute a checksum, so a "fast" result that
  produced the wrong answer is caught.
- **Sanitizers**: the `debug` preset runs every case once with ASan/UBSan, and the false-sharing
  experiment once with TSan.

## Roadmap

```mermaid
gantt
    title CacheLab roadmap
    dateFormat YYYY-MM-DD
    axisFormat %b %d
    section Foundation
    Read LEARNING.md parts 1 and 2         :a1, 2026-12-14, 7d
    CMake presets, build_info, layout      :a2, after a1, 3d
    Timer, clobber, stats, JSON reporter   :a3, after a2, 5d
    Environment capture macOS              :a4, after a3, 2d
    section Counters
    Null backend                           :b1, after a3, 1d
    kperf backend macOS                    :b2, after a4, 5d
    perf_event backend Linux               :b3, after b2, 3d
    section Experiments
    01 cache hierarchy                     :c1, after b2, 6d
    02 line alignment                      :c2, after c1, 3d
    03 false sharing                       :c3, after c2, 4d
    04 branch prediction                   :c4, after c3, 3d
    05 AoS vs SoA                          :c5, after c4, 4d
    06 allocators                          :c6, after c5, 5d
    07 SIMD                                :c7, after c6, 6d
    section Publishing
    plot.py and compare.py                 :d1, after c1, 4d
    Linux x86 run and comparison           :d2, after c7, 4d
    BENCHMARKS.md and write-ups            :d3, after d2, 5d
```

Milestones:

1. **M0 harness**: `cachelab --filter noop` prints a stable ns/op for an empty loop and a JSON

   file with a full environment record.

2. **M1 counters**: `sudo ./cachelab --counters core` shows cycles and instructions that agree

   with the timer (cycles divided by ns is close to the clock frequency).

3. **M2 first result**: experiment 01 latency staircase plotted, with L1/L2/DRAM steps lining up

   with the cache sizes in the environment record.

4. **M3 full suite**: all seven experiments, each with a README write-up.
5. **M4 second machine**: the same suite on Linux x86-64, with a comparison page.

## Decisions

| Decision       | Choice                      | Reason                                                                                           |
| -------------- | --------------------------- | ------------------------------------------------------------------------------------------------ |
| Language       | C++20                       | `std::span`, concepts, `std::bit_cast`, `alignas`, `std::hardware_destructive_interference_size` |
| Build          | CMake + Ninja, presets      | Same as the other projects; one preset per flag variant                                          |
| Harness        | Own, small                  | macOS counters, own schema, learning value                                                       |
| Output         | JSON Lines                  | Append-only, easy to stream, easy to load in pandas                                              |
| Plots          | Python, pandas + matplotlib | Fast to iterate; generated files committed under `docs/img`                                      |
| Statistic      | Median, with min and MAD    | Robust to outliers from OS interrupts                                                            |
| macOS counters | Private kperf framework     | Only programmatic option on Apple Silicon; Instruments is used to cross-check                    |
| Tests          | GoogleTest via FetchContent | Same as the other projects                                                                       |
