# 00 noop: what the harness costs

Three calibration cases that every other measurement should sit well above.

| Case | One op is | Use |
|---|---|---|
| `empty-loop` | one loop iteration with `do_not_optimize` | the floor of any measurement |
| `clock-read` | one call to the monotonic clock | the cost a per-op timer would add |
| `add-chain` | one dependent integer add | one cycle of latency, so 1 / (ns/op) is the clock the core ran at |

```sh
./build/release-O3/experiments/cachelab_00_noop
```
