# 04 Branch prediction

## Hypothesis

A conditional branch is almost free when the predictor guesses it right. When it guesses wrong, the
core throws away the work it did after the branch and refetches, which costs roughly the pipeline
depth: around 13 to 20 cycles. The cost should therefore depend on how predictable the condition
is, not on how often it is taken:

- **Random data.** The cost should be near zero at 0% and 100% taken, and peak at 50%.
- **Sorted data.** The cost should stay flat at every percentage.
- **Branchless version.** No branch, so the cost should be flat everywhere.
- **Repeating patterns.** The predictor should learn them until the period outgrows the history it
  can keep.

## Method

| Case | One op | Sweep | Counters |
|---|---|---|---|
| `threshold/branchy` | one element of `if (v >= 128) sum += v` over 64 Ki bytes in L1 | sorted 0/1; taken 0 to 100% step 10 | core, branch |
| `threshold/branchless` | the same with `sum += v & -(v >= 128)` | same | core, branch |
| `pattern/period` | one element, with a random taken/not-taken pattern of `period` repeated | period 2 to 32768 | core, branch |

- **Forcing a real branch.** An empty `asm volatile` inside the branch keeps the compiler from turning it into a conditional select, or vectorizing it. The hardware really executes one branch per element. The branchless loop has the same barrier on every iteration, so the two differ only in the branch.
- **Data.** The data fits in L1, so the loop is never waiting on memory.
- **Self-check.** Every pass must produce the sum computed in setup.

## Results

Apple M1 Pro, `release-O3`, on battery in Low Power Mode, ns per element:

| Taken | branchy, random | branchy, sorted | branchless |
|---|---|---|---|
| 0% | 0.38 | 0.38 | 0.42 |
| 50% | 3.87 | 0.38 | 0.42 |
| 100% | 0.38 | 0.38 | 0.42 |

A repeating pattern is predicted perfectly up to period 4, costs about 0.73 ns up to period
4,096 and is lost by 16,384 (3.01 ns). Full tables: [docs/BENCHMARKS.md](../../docs/BENCHMARKS.md#04-branch-prediction).

## Explanation

Every part of the hypothesis held. One misprediction costs about 7.0 ns, 18 to 19 cycles at
this clock. The four build variants agree within 1% at the 50% point, as they should: the
barrier keeps the branch real in all of them.

## Reproduce

```sh
sudo ./build/release-O3/experiments/cachelab_04_branch_prediction --out results/04.jsonl
```
