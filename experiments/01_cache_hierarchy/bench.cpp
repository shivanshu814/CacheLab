// 01 cache hierarchy: latency, bandwidth and stride across working sets from L1 to DRAM.
#include <cstddef>
#include <cstdint>
#include <vector>

#include "cachelab/bench.hpp"
#include "cachelab/memory.hpp"
#include "cachelab/random.hpp"

using namespace cachelab;

namespace {

// Powers of two plus the midpoint 1.5x between each, so the staircase steps are located finely.
std::vector<std::int64_t> working_sets(std::int64_t lo, std::int64_t hi) {
    std::vector<std::int64_t> out;
    for (const std::int64_t v : pow2_range(lo, hi)) {
        out.push_back(v);
        if (v * 3 / 2 < hi) out.push_back(v * 3 / 2);
    }
    return out;
}

// One node per cache line; each node's first word points at the next node of a single random
// cycle, so every load depends on the previous one and the prefetcher cannot guess the next line.
struct Chase {
    AlignedBuffer<std::byte> buf;
    std::size_t nodes = 0;
    void* cursor = nullptr;

    Chase(std::size_t bytes, std::uint64_t seed) : buf(bytes) {
        const std::size_t line = cache_line_size();
        nodes = bytes / line;
        const auto next = sattolo_cycle(nodes, seed);
        std::byte* base = buf.data();
        for (std::size_t i = 0; i < nodes; ++i) {
            *reinterpret_cast<void**>(base + i * line) = base + static_cast<std::size_t>(next[i]) * line;
        }
        cursor = base;
    }
};

}  // namespace

CACHELAB_BENCH("latency/random")
    .sweep("bytes", working_sets(4_KiB, 1_GiB))
    .counters({CounterGroup::core, CounterGroup::l1d, CounterGroup::llc})
    .setup([](State& s) { s.emplace_fixture<Chase>(s.size_param("bytes"), 42); })
    .run([](State& s, std::uint64_t n) {
        auto& c = s.fixture<Chase>();
        void* p = c.cursor;
        for (std::uint64_t k = 0; k < n; ++k) p = *static_cast<void**>(p);
        do_not_optimize(p);
        c.cursor = p;
    })
    .validate([](State& s) {
        // Following the chain for exactly `nodes` hops must come back to where it started.
        auto& c = s.fixture<Chase>();
        void* p = c.cursor;
        for (std::size_t k = 0; k < c.nodes; ++k) p = *static_cast<void**>(p);
        return p == c.cursor;
    });

namespace {

struct Stream {
    AlignedBuffer<std::uint64_t> buf;
    std::uint64_t last = 0;

    explicit Stream(std::size_t bytes) : buf(bytes / sizeof(std::uint64_t)) {
        for (std::size_t i = 0; i < buf.size(); ++i) buf[i] = i;
    }

    std::uint64_t expected_sum() const {
        const std::uint64_t n = buf.size();
        return n * (n - 1) / 2;
    }
};

// Four independent accumulators so the loop is limited by loads, not by one add chain.
std::uint64_t sum(const std::uint64_t* p, std::size_t n) {
    std::uint64_t a = 0, b = 0, c = 0, d = 0;
    std::size_t i = 0;
    for (; i + 4 <= n; i += 4) {
        a += p[i];
        b += p[i + 1];
        c += p[i + 2];
        d += p[i + 3];
    }
    for (; i < n; ++i) a += p[i];
    return a + b + c + d;
}

}  // namespace

// One op is one full pass over the working set.
CACHELAB_BENCH("bandwidth/read")
    .sweep("bytes", working_sets(4_KiB, 1_GiB))
    .counters({CounterGroup::core, CounterGroup::l1d})
    .bytes_per_op([](const State& s) { return static_cast<double>(s.param("bytes")); })
    .setup([](State& s) { s.emplace_fixture<Stream>(s.size_param("bytes")); })
    .run([](State& s, std::uint64_t n) {
        auto& st = s.fixture<Stream>();
        std::uint64_t total = 0;
        for (std::uint64_t k = 0; k < n; ++k) {
            total = sum(st.buf.data(), st.buf.size());
            do_not_optimize(total);
            clobber_memory();
        }
        st.last = total;
    })
    .validate([](State& s) {
        auto& st = s.fixture<Stream>();
        return st.last == st.expected_sum();
    });

CACHELAB_BENCH("bandwidth/write")
    .sweep("bytes", working_sets(4_KiB, 1_GiB))
    .counters({CounterGroup::core, CounterGroup::l1d})
    .bytes_per_op([](const State& s) { return static_cast<double>(s.param("bytes")); })
    .setup([](State& s) { s.emplace_fixture<Stream>(s.size_param("bytes")); })
    .run([](State& s, std::uint64_t n) {
        auto& st = s.fixture<Stream>();
        std::uint64_t* p = st.buf.data();
        const std::size_t count = st.buf.size();
        for (std::uint64_t k = 0; k < n; ++k) {
            for (std::size_t i = 0; i < count; ++i) p[i] = i + k;
            clobber_memory();
        }
        st.last = n;
    })
    .validate([](State& s) {
        auto& st = s.fixture<Stream>();
        const std::uint64_t k = st.last - 1;
        for (std::size_t i = 0; i < st.buf.size(); ++i) {
            if (st.buf[i] != i + k) return false;
        }
        return true;
    });

namespace {

struct Strided {
    AlignedBuffer<std::byte> buf;
    std::size_t stride;
    std::size_t touches;
    std::uint64_t last_sum = 0;
    std::uint64_t last_n = 0;

    Strided(std::size_t bytes, std::size_t stride_bytes)
        : buf(bytes), stride(stride_bytes), touches(bytes / stride_bytes) {
        for (std::size_t i = 0; i < touches; ++i) *reinterpret_cast<std::uint64_t*>(buf.data() + i * stride) = 1;
    }
};

}  // namespace

// One op is one 8-byte load; consecutive loads are `stride` bytes apart and independent.
CACHELAB_BENCH("stride/read")
    .sweep("bytes", {256_KiB, 64_MiB})
    .sweep("stride", pow2_range(8, 4096))
    .counters({CounterGroup::core, CounterGroup::l1d})
    .setup([](State& s) { s.emplace_fixture<Strided>(s.size_param("bytes"), s.size_param("stride")); })
    .run([](State& s, std::uint64_t n) {
        auto& st = s.fixture<Strided>();
        const std::byte* base = st.buf.data();
        std::uint64_t a = 0, b = 0;
        for (std::uint64_t left = n; left > 0;) {
            const std::size_t count = left < st.touches ? static_cast<std::size_t>(left) : st.touches;
            std::size_t i = 0;
            for (; i + 2 <= count; i += 2) {
                a += *reinterpret_cast<const std::uint64_t*>(base + i * st.stride);
                b += *reinterpret_cast<const std::uint64_t*>(base + (i + 1) * st.stride);
            }
            for (; i < count; ++i) a += *reinterpret_cast<const std::uint64_t*>(base + i * st.stride);
            left -= count;
        }
        do_not_optimize(a);
        do_not_optimize(b);
        st.last_sum = a + b;
        st.last_n = n;
    })
    .validate([](State& s) {
        // Every touched word holds 1, so a run of n loads sums to exactly n.
        const auto& st = s.fixture<Strided>();
        return st.last_sum == st.last_n;
    });
