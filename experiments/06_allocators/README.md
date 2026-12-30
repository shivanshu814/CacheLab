# 06 Allocators

## Hypothesis

A general-purpose allocator does real work on every call: size classes, free lists, thread caches,
and sometimes a lock. An arena that only bumps a pointer should be an order of magnitude cheaper.
The more lasting cost is layout, though. Objects allocated after the heap has churned land in
scattered holes, so a structure built from them is slow to traverse long after the allocation is
done. The system allocator should also slow down as threads contend.

## Method

| Case | One op | Sweep | Counters |
|---|---|---|---|
| `alloc/malloc` | one `malloc` and its `free` | 16, 64, 256, 4096 bytes | core, l1d |
| `alloc/pmr-pool` | one allocate and deallocate on `std::pmr::unsynchronized_pool_resource` | same | core, l1d |
| `alloc/pmr-monotonic` | one allocate on `std::pmr::monotonic_buffer_resource`, released per batch | same | core, l1d |
| `alloc/bump` | one pointer bump in a 64-byte-aligned arena, reset per batch | same | core, l1d |
| `alloc/malloc-threads` | one 64-byte `malloc` and `free` on every thread at once | threads 1, 4, all | core |
| `traverse/list` | one node visited in a linked list of 32-byte nodes | build: arena, fresh malloc, malloc after churn; 4 Ki, 128 Ki, 2 Mi nodes | core, l1d |

- **Batches.** Allocations are made in batches of 1024 and freed in a fixed shuffled order, so the allocator sees interleaved frees rather than a stack.
- **Touching each block.** One byte is written into each block, so the compiler cannot remove a malloc/free pair. The writes are folded into a checksum that the self-check compares against the value computed per batch.
- **Churn.** "After churn" fills the heap with three times as many blocks of mixed sizes, frees a random three quarters of them, then allocates the list nodes into the holes.
- **Not included.** mimalloc and jemalloc are not measured. Adding them would add dependencies.

## Results

Apple M1 Pro, `release-O3`, on battery in Low Power Mode, ns per 64-byte allocation:

| Allocator | ns |
|---|---|
| `malloc` + `free` | 21.9 |
| `malloc` + `free`, all 10 threads | 94.9 |
| pmr pool | 368 |
| pmr monotonic | 2.99 |
| bump arena | 1.02 |

List traversal costs about 1.3 ns per node for all three builds. Full tables:
[docs/BENCHMARKS.md](../../docs/BENCHMARKS.md#06-allocators).

## Explanation

The arena is 20 times cheaper than `malloc`, and `malloc` slows 4.4 times under 10 threads, both
as expected. Two things were not: the pmr pool resource is far slower than `malloc` in this
shuffled-free pattern (not investigated), and a list built after heap churn traverses as fast as
one built in an arena, so the layout hypothesis failed for these same-size nodes.

## Reproduce

```sh
sudo ./build/release-O3/experiments/cachelab_06_allocators --out results/06.jsonl
```
