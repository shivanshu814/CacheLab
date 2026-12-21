// 03 false sharing: threads that never touch each other's data still slow each other down when
// their data shares a cache line.
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <new>
#include <vector>

#include "cachelab/bench.hpp"
#include "cachelab/memory.hpp"
#include "cachelab/thread_pool.hpp"

using namespace cachelab;

namespace {

std::vector<std::int64_t> thread_counts() {
    std::vector<std::int64_t> out;
    const auto cpus = static_cast<std::int64_t>(logical_cpu_count());
    for (std::int64_t t = 1; t <= cpus && t <= 8; t *= 2) out.push_back(t);
    if (cpus > out.back()) out.push_back(cpus);
    return out;
}

std::vector<std::int64_t> qos_classes() {
#if defined(__APPLE__)
    return {0, 1};  // 1 runs every thread at background QoS, which keeps them on E-cores
#else
    return {0};
#endif
}

using Slot = std::atomic<std::uint64_t>;
static_assert(sizeof(Slot) == 8 && std::atomic<std::uint64_t>::is_always_lock_free);

// One counter per thread, `pad` bytes apart: 8 packs them into shared lines, 64 or 128 gives each
// its own line on x86-64 or Apple Silicon.
struct Counters {
    ThreadPool pool;
    AlignedBuffer<std::byte> buf;
    std::size_t pad;
    std::uint64_t per_thread_total = 0;

    Counters(unsigned threads, std::size_t pad_bytes, Qos qos)
        : pool(threads, qos), buf(threads * pad_bytes + 256, 256), pad(pad_bytes) {
        for (unsigned i = 0; i < threads; ++i) ::new (static_cast<void*>(slot_ptr(i))) Slot(0);
    }

    std::byte* slot_ptr(unsigned i) noexcept { return buf.data() + i * pad; }
    Slot& slot(unsigned i) noexcept { return *std::launder(reinterpret_cast<Slot*>(slot_ptr(i))); }
};

Qos qos_of(const State& s) { return s.param("background") == 1 ? Qos::background : Qos::interactive; }

}  // namespace

// One op is one increment by every thread at once. A load and a store, no atomic read-modify-write,
// so the only cost of sharing a line is moving it between cores.
CACHELAB_BENCH("private/increment")
    .sweep("threads", thread_counts())
    .sweep("pad", {8, 64, 128})
    .sweep("background", qos_classes())
    .counters({CounterGroup::core, CounterGroup::mem})
    .setup([](State& s) {
        s.emplace_fixture<Counters>(static_cast<unsigned>(s.param("threads")), s.size_param("pad"), qos_of(s));
    })
    .run([](State& s, std::uint64_t n) {
        auto& c = s.fixture<Counters>();
        const bool background = qos_of(s) == Qos::background;
        if (background) apply_qos(Qos::background);
        c.pool.run([&](unsigned i) {
            Slot& slot = c.slot(i);
            for (std::uint64_t k = 0; k < n; ++k) {
                slot.store(slot.load(std::memory_order_relaxed) + 1, std::memory_order_relaxed);
            }
        });
        if (background) apply_qos(Qos::interactive);
        c.per_thread_total += n;
    })
    .validate([](State& s) {
        auto& c = s.fixture<Counters>();
        for (unsigned i = 0; i < c.pool.size(); ++i) {
            if (c.slot(i).load() != c.per_thread_total) return false;
        }
        return true;
    });

// The same per-thread counters updated with an atomic add, as per-thread statistics usually are.
// A read-modify-write must own the line, so it cannot hide in the store buffer.
CACHELAB_BENCH("private/atomic-add")
    .sweep("threads", thread_counts())
    .sweep("pad", {8, 64, 128})
    .sweep("background", qos_classes())
    .counters({CounterGroup::core, CounterGroup::mem})
    .setup([](State& s) {
        s.emplace_fixture<Counters>(static_cast<unsigned>(s.param("threads")), s.size_param("pad"), qos_of(s));
    })
    .run([](State& s, std::uint64_t n) {
        auto& c = s.fixture<Counters>();
        const bool background = qos_of(s) == Qos::background;
        if (background) apply_qos(Qos::background);
        c.pool.run([&](unsigned i) {
            Slot& slot = c.slot(i);
            for (std::uint64_t k = 0; k < n; ++k) slot.fetch_add(1, std::memory_order_relaxed);
        });
        if (background) apply_qos(Qos::interactive);
        c.per_thread_total += n;
    })
    .validate([](State& s) {
        auto& c = s.fixture<Counters>();
        for (unsigned i = 0; i < c.pool.size(); ++i) {
            if (c.slot(i).load() != c.per_thread_total) return false;
        }
        return true;
    });

// True sharing for contrast: every thread does an atomic add on the same counter.
CACHELAB_BENCH("shared/atomic-add")
    .sweep("threads", thread_counts())
    .sweep("background", qos_classes())
    .counters({CounterGroup::core, CounterGroup::mem})
    .setup([](State& s) { s.emplace_fixture<Counters>(static_cast<unsigned>(s.param("threads")), 128, qos_of(s)); })
    .run([](State& s, std::uint64_t n) {
        auto& c = s.fixture<Counters>();
        const bool background = qos_of(s) == Qos::background;
        if (background) apply_qos(Qos::background);
        c.pool.run([&](unsigned) {
            Slot& shared = c.slot(0);
            for (std::uint64_t k = 0; k < n; ++k) shared.fetch_add(1, std::memory_order_relaxed);
        });
        if (background) apply_qos(Qos::interactive);
        c.per_thread_total += n;
    })
    .validate([](State& s) {
        auto& c = s.fixture<Counters>();
        return c.slot(0).load() == c.per_thread_total * c.pool.size();
    });
