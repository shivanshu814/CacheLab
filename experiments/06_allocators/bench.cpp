// 06 allocators: what allocation costs with different allocators, and how much the resulting
// memory layout costs later, when the allocated objects are traversed.
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <memory_resource>
#include <numeric>
#include <vector>

#include "cachelab/bench.hpp"
#include "cachelab/memory.hpp"
#include "cachelab/random.hpp"
#include "cachelab/thread_pool.hpp"

using namespace cachelab;

namespace {

constexpr std::size_t kBatch = 1024;

// Allocations are made in batches and freed in a fixed shuffled order, so the allocator sees
// interleaved frees rather than a stack.
struct Batch {
    std::size_t size;
    std::vector<void*> ptrs = std::vector<void*>(kBatch, nullptr);
    std::vector<std::uint32_t> free_order = std::vector<std::uint32_t>(kBatch);
    std::uint64_t allocations = 0;
    std::uint64_t checksum = 0;
    std::uint64_t expected = 0;

    explicit Batch(std::size_t bytes) : size(bytes) {
        std::iota(free_order.begin(), free_order.end(), 0U);
        Rng rng(3);
        shuffle(free_order.begin(), free_order.end(), rng);
    }
};

// Writes one byte into each block so the allocation cannot be optimized away, and folds the
// write into a checksum the self-check can verify.
inline void touch(Batch& b, void* p, std::size_t i) noexcept {
    auto* bytes = static_cast<unsigned char*>(p);
    bytes[0] = static_cast<unsigned char>(i);
    b.checksum += bytes[0];
    do_not_optimize(p);
}

// Sum of (i mod 256) for i in [0, count): what touch() adds over one batch of `count`.
constexpr std::uint64_t batch_checksum(std::uint64_t count) noexcept {
    constexpr std::uint64_t full = 255 * 256 / 2;
    const std::uint64_t rest = count % 256;
    return count / 256 * full + rest * (rest - (rest > 0 ? 1 : 0)) / 2;
}

template <class Alloc, class Free, class Reset>
void churn(Batch& b, std::uint64_t n, Alloc&& alloc, Free&& release, Reset&& reset) {
    for (std::uint64_t done = 0; done < n;) {
        const std::size_t count = n - done < kBatch ? static_cast<std::size_t>(n - done) : kBatch;
        for (std::size_t i = 0; i < count; ++i) {
            b.ptrs[i] = alloc(b.size);
            touch(b, b.ptrs[i], i);
        }
        for (std::size_t k = 0; k < kBatch; ++k) {
            const std::uint32_t i = b.free_order[k];
            if (i < count) release(b.ptrs[i], b.size);
        }
        reset();
        b.expected += batch_checksum(count);
        done += count;
    }
    b.allocations += n;
}

bool batch_ok(const Batch& b) { return b.allocations > 0 && b.checksum == b.expected; }

bool check_batch(State& s) { return batch_ok(s.fixture<Batch>()); }

const std::vector<std::int64_t> kSizes{16, 64, 256, 4096};

struct PoolBatch : Batch {
    std::pmr::unsynchronized_pool_resource pool;
    using Batch::Batch;
};

struct MonotonicBatch : Batch {
    std::vector<std::byte> arena;
    std::pmr::monotonic_buffer_resource mono;
    explicit MonotonicBatch(std::size_t bytes)
        : Batch(bytes), arena(kBatch * (bytes + 16)), mono(arena.data(), arena.size(), std::pmr::null_memory_resource()) {}
};

// The simplest allocator: bump a pointer, free nothing, reset the whole arena at once.
struct BumpBatch : Batch {
    AlignedBuffer<std::byte> arena;
    std::size_t used = 0;
    explicit BumpBatch(std::size_t bytes) : Batch(bytes), arena(kBatch * ((bytes + 15) / 16 * 16), 64) {}
    void* allocate(std::size_t bytes) noexcept {
        void* p = arena.data() + used;
        used += (bytes + 15) / 16 * 16;
        return p;
    }
};

}  // namespace

// One op is one allocation and its free.
CACHELAB_BENCH("alloc/malloc")
    .sweep("bytes", kSizes)
    .counters({CounterGroup::core, CounterGroup::l1d})
    .setup([](State& s) { s.emplace_fixture<Batch>(s.size_param("bytes")); })
    .run([](State& s, std::uint64_t n) {
        churn(s.fixture<Batch>(), n, [](std::size_t b) { return std::malloc(b); },
              [](void* p, std::size_t) { std::free(p); }, [] {});
    })
    .validate(check_batch);

CACHELAB_BENCH("alloc/pmr-pool")
    .sweep("bytes", kSizes)
    .counters({CounterGroup::core, CounterGroup::l1d})
    .setup([](State& s) { s.emplace_fixture<PoolBatch>(s.size_param("bytes")); })
    .run([](State& s, std::uint64_t n) {
        auto& b = s.fixture<PoolBatch>();
        churn(b, n, [&](std::size_t bytes) { return b.pool.allocate(bytes, 16); },
              [&](void* p, std::size_t bytes) { b.pool.deallocate(p, bytes, 16); }, [] {});
    })
    .validate([](State& s) {
        return batch_ok(s.fixture<PoolBatch>());
    });

CACHELAB_BENCH("alloc/pmr-monotonic")
    .sweep("bytes", kSizes)
    .counters({CounterGroup::core, CounterGroup::l1d})
    .setup([](State& s) { s.emplace_fixture<MonotonicBatch>(s.size_param("bytes")); })
    .run([](State& s, std::uint64_t n) {
        auto& b = s.fixture<MonotonicBatch>();
        churn(b, n, [&](std::size_t bytes) { return b.mono.allocate(bytes, 16); },
              [](void*, std::size_t) {}, [&] { b.mono.release(); });
    })
    .validate([](State& s) {
        return batch_ok(s.fixture<MonotonicBatch>());
    });

CACHELAB_BENCH("alloc/bump")
    .sweep("bytes", kSizes)
    .counters({CounterGroup::core, CounterGroup::l1d})
    .setup([](State& s) { s.emplace_fixture<BumpBatch>(s.size_param("bytes")); })
    .run([](State& s, std::uint64_t n) {
        auto& b = s.fixture<BumpBatch>();
        churn(b, n, [&](std::size_t bytes) { return b.allocate(bytes); }, [](void*, std::size_t) {},
              [&] { b.used = 0; });
    })
    .validate([](State& s) {
        return batch_ok(s.fixture<BumpBatch>());
    });

namespace {

std::vector<std::int64_t> thread_counts() {
    std::vector<std::int64_t> out{1};
    const auto cpus = static_cast<std::int64_t>(logical_cpu_count());
    if (cpus >= 4) out.push_back(4);
    if (cpus > out.back()) out.push_back(cpus);
    return out;
}

struct ThreadedBatches {
    ThreadPool pool;
    std::vector<Batch> batches;
    ThreadedBatches(unsigned threads, std::size_t bytes) : pool(threads), batches(threads, Batch(bytes)) {}
};

}  // namespace

// One op is one malloc and free on every thread at once: how the system allocator scales.
CACHELAB_BENCH("alloc/malloc-threads")
    .sweep("threads", thread_counts())
    .counters({CounterGroup::core})
    .setup([](State& s) { s.emplace_fixture<ThreadedBatches>(static_cast<unsigned>(s.param("threads")), 64); })
    .run([](State& s, std::uint64_t n) {
        auto& t = s.fixture<ThreadedBatches>();
        t.pool.run([&](unsigned i) {
            churn(t.batches[i], n, [](std::size_t b) { return std::malloc(b); },
                  [](void* p, std::size_t) { std::free(p); }, [] {});
        });
    })
    .validate([](State& s) {
        for (const auto& b : s.fixture<ThreadedBatches>().batches) {
            if (!batch_ok(b)) return false;
        }
        return true;
    });

namespace {

struct Node {
    Node* next;
    std::uint64_t value;
    std::uint64_t pad[2];
};
static_assert(sizeof(Node) == 32);

// A list of `count` nodes linked in allocation order. build 0: one contiguous arena. build 1:
// malloc into a fresh heap. build 2: malloc after churn, so nodes land in scattered holes.
struct List {
    AlignedBuffer<Node> arena;
    std::vector<Node*> owned;
    Node* head = nullptr;
    std::size_t count;
    std::uint64_t last = 0;

    List(std::size_t n, int build) : count(n) {
        std::vector<Node*> nodes(n);
        if (build == 0) {
            arena = AlignedBuffer<Node>(n, 64);
            for (std::size_t i = 0; i < n; ++i) nodes[i] = &arena[i];
        } else {
            std::vector<void*> filler;
            if (build == 2) {
                // Interleave the heap with blocks of mixed sizes, then free a random three quarters.
                Rng rng(5);
                filler.resize(n * 3);
                for (auto& p : filler) p = std::malloc(16 + 16 * rng.below(8));
                shuffle(filler.begin(), filler.end(), rng);
                for (std::size_t i = 0; i < filler.size() * 3 / 4; ++i) {
                    std::free(filler[i]);
                    filler[i] = nullptr;
                }
            }
            for (std::size_t i = 0; i < n; ++i) {
                nodes[i] = static_cast<Node*>(std::malloc(sizeof(Node)));
                if (!nodes[i]) throw std::bad_alloc();
                owned.push_back(nodes[i]);
            }
            for (void* p : filler) std::free(p);
        }
        for (std::size_t i = 0; i < n; ++i) {
            nodes[i]->value = i;
            nodes[i]->next = i + 1 < n ? nodes[i + 1] : nullptr;
        }
        head = nodes[0];
    }

    ~List() {
        for (Node* p : owned) std::free(p);
    }

    List(const List&) = delete;
    List& operator=(const List&) = delete;
};

}  // namespace

// One op is one node visited; n is a multiple of the list length, so runs are whole traversals.
CACHELAB_BENCH("traverse/list")
    .sweep("build", {0, 1, 2})
    .sweep("nodes", {4096, 131072, 2'097'152})
    .counters({CounterGroup::core, CounterGroup::l1d})
    .ops_granularity([](const State& s) { return static_cast<std::uint64_t>(s.param("nodes")); })
    .setup([](State& s) { s.emplace_fixture<List>(s.size_param("nodes"), static_cast<int>(s.param("build"))); })
    .run([](State& s, std::uint64_t n) {
        auto& l = s.fixture<List>();
        const std::uint64_t passes = n / l.count;
        std::uint64_t sum = 0;
        for (std::uint64_t p = 0; p < passes; ++p) {
            sum = 0;
            for (const Node* node = l.head; node; node = node->next) sum += node->value;
            do_not_optimize(sum);
        }
        l.last = sum;
    })
    .validate([](State& s) {
        const auto& l = s.fixture<List>();
        return l.last == l.count * (l.count - 1) / 2;
    });
