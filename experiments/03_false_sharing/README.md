# 03 False sharing

## Hypothesis

Each core caches whole lines. If two threads write different variables that sit in the same line,
every write has to take the line away from the other core. The threads never share data, but they
still pay for coherence traffic. With each counter on its own line, adding threads should not slow
any of them down. Packed into one line, the cost per increment should grow with the number of
threads and could approach that of a truly shared atomic.

## Method

| Case | One op | Sweep | Counters |
|---|---|---|---|
| `private/increment` | one plain increment (relaxed load and store) by every thread at once, each on its own counter | threads 1, 2, 4, 8, all; pad 8, 64, 128 bytes | core, mem |
| `private/atomic-add` | one relaxed `fetch_add` by every thread, each on its own counter | same as above | core, mem |
| `shared/atomic-add` | one `fetch_add` by every thread on a single counter (true sharing) | threads | core, mem |

- **Threads.** They come from a persistent pool, and the calling thread does slot 0's work. Starting a sample costs a wake-up, not a thread creation.
- **Placement.** Workers are pinned to CPU `i` on Linux. On macOS, where threads cannot be pinned, they run at interactive QoS. "all" threads on an M1 Pro includes its 2 E-cores.
- **Minimum work.** Every run does a multiple of 2^18 increments per thread, so waking the pool is a negligible part of a sample. Without it, calibration could stop at a single op whose time was all wake-up latency.
- **Not measured: E-cores alone.** Background QoS confines threads to the 2 E-cores, so any sweep past 2 threads would measure time-slicing rather than coherence traffic.
- **Padding.** A pad of 8 puts up to 16 counters in one 128-byte line. A pad of 64 separates them on x86 but leaves pairs sharing a 128-byte Apple line. A pad of 128 separates them on both.
- **Self-check.** Every counter must equal the total number of increments its thread made. For the shared atomic, the counter must equal that total times the number of threads.
- **Counters.** Hardware counters cover the calling thread only, so they show what slot 0 experienced.

## Results

Apple M1 Pro, `release-O3`, on battery in Low Power Mode. Relaxed `fetch_add`, ns per increment:

| Threads | pad 8 B | pad 64 B | pad 128 B | one shared counter |
|---|---|---|---|---|
| 1 | 2.49 | 2.48 | 2.48 | 2.50 |
| 2 | 12.3 | 3.11 | 2.48 | 14.2 |
| 4 | 73.0 | 4.73 | 2.52 | 65.7 |
| 8 | 205 | 7.23 | 2.76 | 218 |

Full tables and charts: [docs/BENCHMARKS.md](../../docs/BENCHMARKS.md#03-false-sharing).

## Explanation

Packed private counters cost as much as a truly shared one (205 against 218 ns at 8 threads),
74 times a counter on its own line. A pad of 64 bytes is still 2.6 times slower than 128,
because the line is 128 bytes. A plain increment is much less sensitive (1.4x at 8 threads),
which the hypothesis did not expect; `l1d_store_misses` would confirm why and was not
available in this run.

## Reproduce

```sh
sudo ./build/release-O3/experiments/cachelab_03_false_sharing --out results/03.jsonl
```
