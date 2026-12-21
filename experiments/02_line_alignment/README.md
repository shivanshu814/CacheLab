# 02 Line alignment

## Hypothesis

An access that fits inside one cache line costs the same wherever it sits in that line. An access
that spans two lines needs both lines, so it should cost more. One that spans two pages also needs
two address translations, so it should cost much more. Packing struct fields removes padding,
which puts more records in each line. That should help a scan that is bound by memory, even though
the packed fields are misaligned.

## Method

| Case | One op | Sweep | Counters |
|---|---|---|---|
| `split/load` | one independent 8-byte load, `offset` bytes into a two-line block (64 blocks, all in L1) | offset 0 to 252 step 4 | core, l1d |
| `split/store` | one 8-byte store at the same addresses | same | core, l1d |
| `split/page` | one 8-byte load ending `before_end` bytes before a page boundary | 64, 8, 4, 1 | core, l1d |
| `struct/natural-16B` | one pass summing `value` over records `{u8 tag; u64 value}` (16 bytes, aligned) | 4 Ki, 256 Ki, 4 Mi records | core, l1d |
| `struct/packed-9B` | the same records packed to 9 bytes, so `value` is misaligned | same | core, l1d |

- **Loads and stores.** All of them go through `memcpy`, which compiles to a single unaligned load or store with no undefined behavior.
- **Self-checks.** Each stored word is 1, so a run of n loads must sum to n. Each struct scan must sum to n(n-1)/2.

## Results

Measured in the full run. See [docs/BENCHMARKS.md](../../docs/BENCHMARKS.md#02-line-alignment).

## Explanation

Filled in from the full run. An early run on the M1 Pro, on battery with Low Power Mode (2.65 GHz), already shows the shape:

| Access | Cost per load |
|---|---|
| Within a line, at any offset | 0.38 ns |
| Splitting a 128-byte line | 0.38 ns: no throughput penalty |
| Splitting a 16 KiB page | 28 ns: about 75 times slower |

## Reproduce

```sh
sudo ./build/release-O3/experiments/cachelab_02_line_alignment --out results/02.jsonl
```
