# 05 AoS vs SoA

## Hypothesis

With an array of structs (AoS), a loop that needs one field of a 64-byte particle still moves the
whole particle through the caches. A struct of arrays (SoA) keeps each field contiguous, so the loop
only moves what it uses, and adjacent particles sit in adjacent SIMD lanes. SoA should therefore
win by up to 16x when few fields are touched. The gap should shrink as more fields are touched,
and vanish when all of them are. An AoSoA layout (blocks of 8 particles, field-major inside a
block) should keep SoA's SIMD-friendly lanes while touching fewer distinct streams.

## Method

| Case | Layout | One op | Sweep | Counters |
|---|---|---|---|---|
| `aos` | `Particle { float f[16]; }[count]` (64 bytes each) | one particle updated | count 2 Ki (L1), 32 Ki (L2), 2 Mi (DRAM); fields 1, 2, 4, 8, 16 | core, l1d |
| `soa` | 16 arrays of `count` floats | same | same | core, l1d |
| `aosoa-8` | `Block { float f[16][8]; }[count / 8]` | same | same | core, l1d |

- **The update.** With 1 field, it adds `dt` to field 0. With F fields, each of the first F/2 fields advances by the field 8 places later times `dt` (`x += v * dt`).
- **Ordering.** Ops walk the particles cyclically. Every layout applies the same per-particle arithmetic in the same order.
- **SoA loop.** It runs one field pair at a time with `__restrict` pointers, so each inner loop streams two arrays and vectorizes. A first version indexed 16 pointers from an array: the compiler could not rule out aliasing, did not vectorize, and made SoA look slower than AoS at 16 fields. That was a codegen artifact, not a layout effect.
- **Self-check.** For three particles, the update is replayed `total / count` times (plus one where the cursor had passed) and must match every field bit for bit.

## Results

Apple M1 Pro, `release-O3`, on battery in Low Power Mode, ns per particle with one field touched:

| Particles | AoS | SoA | AoSoA-8 | AoS / SoA |
|---|---|---|---|---|
| 2 Ki (L1) | 0.330 | 0.061 | 0.102 | 5.4x |
| 32 Ki (L2) | 0.954 | 0.062 | 0.199 | 15.5x |
| 2 Mi (DRAM) | 1.318 | 0.108 | 0.782 | 12.2x |

Full tables for 1 to 16 fields and all variants: [docs/BENCHMARKS.md](../../docs/BENCHMARKS.md#05-aos-vs-soa).

## Explanation

SoA wins by up to 15.5x, close to the 16x ceiling. The gap shrinks as fields are added but does
not vanish: it is still 2.0x to 2.4x at 16 fields. With vectorization off (`release-O3-novec`)
AoS and SoA cost the same in L1, so the in-cache win is SIMD; in DRAM SoA is still 2.7x faster,
which is the layout. AoSoA-8 is best only at 16 fields in L1.

## Reproduce

```sh
sudo ./build/release-O3/experiments/cachelab_05_aos_soa --out results/05.jsonl
```
