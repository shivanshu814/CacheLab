// 02 line alignment: what an access costs when it splits a cache line or a page, and what
// packing struct fields buys or costs.
#include <cstddef>
#include <cstdint>
#include <cstring>

#include "cachelab/bench.hpp"
#include "cachelab/memory.hpp"

using namespace cachelab;

namespace {

constexpr std::size_t kBlocks = 64;  // 64 blocks of two lines each stay in L1

inline std::uint64_t load_u64(const std::byte* p) noexcept {
    std::uint64_t v;
    std::memcpy(&v, p, sizeof v);
    return v;
}

inline void store_u64(std::byte* p, std::uint64_t v) noexcept { std::memcpy(p, &v, sizeof v); }

// kBlocks addresses, each `offset` bytes into its own block. One spare block at the end keeps a
// load that straddles the last block's boundary inside the buffer.
struct Offsets {
    AlignedBuffer<std::byte> buf;
    std::size_t block;
    std::size_t offset;
    std::uint64_t last_sum = 0;
    std::uint64_t last_n = 0;

    Offsets(std::size_t block_bytes, std::size_t offset_bytes)
        : buf((kBlocks + 1) * block_bytes), block(block_bytes), offset(offset_bytes) {
        for (std::size_t b = 0; b < kBlocks; ++b) store_u64(buf.data() + b * block + offset, 1);
    }

    std::byte* at(std::size_t b) noexcept { return buf.data() + b * block + offset; }
};

std::uint64_t sum_loads(Offsets& o, std::uint64_t n) {
    std::uint64_t a = 0, c = 0;
    for (std::uint64_t left = n; left > 0;) {
        const std::size_t count = left < kBlocks ? static_cast<std::size_t>(left) : kBlocks;
        std::size_t b = 0;
        for (; b + 2 <= count; b += 2) {
            a += load_u64(o.at(b));
            c += load_u64(o.at(b + 1));
        }
        for (; b < count; ++b) a += load_u64(o.at(b));
        left -= count;
    }
    return a + c;
}

}  // namespace

// One op is one independent 8-byte load at `offset` bytes into a two-line block. Offsets past
// line - 8 make the load span two cache lines.
CACHELAB_BENCH("split/load")
    .sweep("offset", linear_range(0, 252, 4))
    .counters({CounterGroup::core, CounterGroup::l1d})
    .setup([](State& s) { s.emplace_fixture<Offsets>(2 * cache_line_size(), s.size_param("offset")); })
    .run([](State& s, std::uint64_t n) {
        auto& o = s.fixture<Offsets>();
        o.last_sum = sum_loads(o, n);
        do_not_optimize(o.last_sum);
        o.last_n = n;
    })
    .validate([](State& s) {
        const auto& o = s.fixture<Offsets>();
        return o.last_sum == o.last_n;
    });

// One op is one 8-byte store at `offset` bytes into a two-line block.
CACHELAB_BENCH("split/store")
    .sweep("offset", linear_range(0, 252, 4))
    .counters({CounterGroup::core, CounterGroup::l1d})
    .setup([](State& s) { s.emplace_fixture<Offsets>(2 * cache_line_size(), s.size_param("offset")); })
    .run([](State& s, std::uint64_t n) {
        auto& o = s.fixture<Offsets>();
        for (std::uint64_t left = n; left > 0;) {
            const std::size_t count = left < kBlocks ? static_cast<std::size_t>(left) : kBlocks;
            for (std::size_t b = 0; b < count; ++b) store_u64(o.at(b), left);
            clobber_memory();
            left -= count;
        }
        o.last_n = n;
    })
    .validate([](State& s) {
        // The final batch stored its own `left` value, which is at least 1, into the first block.
        auto& o = s.fixture<Offsets>();
        return load_u64(o.at(0)) >= 1;
    });

// One op is one 8-byte load that ends `before_end` bytes before a page boundary; values under 8
// make it span two pages.
CACHELAB_BENCH("split/page")
    .sweep("before_end", {64, 8, 4, 1})
    .counters({CounterGroup::core, CounterGroup::l1d})
    .setup([](State& s) {
        const std::size_t page = page_size();
        s.emplace_fixture<Offsets>(page, page - s.size_param("before_end"));
    })
    .run([](State& s, std::uint64_t n) {
        auto& o = s.fixture<Offsets>();
        o.last_sum = sum_loads(o, n);
        do_not_optimize(o.last_sum);
        o.last_n = n;
    })
    .validate([](State& s) {
        const auto& o = s.fixture<Offsets>();
        return o.last_sum == o.last_n;
    });

namespace {

struct Natural {
    std::uint8_t tag;
    std::uint64_t value;
};

struct __attribute__((packed)) Packed {
    std::uint8_t tag;
    std::uint64_t value;
};

static_assert(sizeof(Natural) == 16 && sizeof(Packed) == 9);

template <class T>
struct Records {
    AlignedBuffer<T> items;
    std::uint64_t last = 0;

    explicit Records(std::size_t count) : items(count) {
        for (std::size_t i = 0; i < count; ++i) {
            items[i].tag = 1;
            items[i].value = i;
        }
    }

    std::uint64_t expected() const {
        const std::uint64_t n = items.size();
        return n * (n - 1) / 2;
    }
};

template <class T>
void register_struct_case(const char* name) {
    Registry::add(CACHELAB_EXPERIMENT_NAME, name)
        .sweep("count", {4096, 262'144, 4'194'304})
        .counters({CounterGroup::core, CounterGroup::l1d})
        .setup([](State& s) { s.emplace_fixture<Records<T>>(s.size_param("count")); })
        .run([](State& s, std::uint64_t n) {
            // One op is one full pass summing `value` over every record.
            auto& r = s.fixture<Records<T>>();
            std::uint64_t total = 0;
            for (std::uint64_t k = 0; k < n; ++k) {
                std::uint64_t sum = 0;
                for (std::size_t i = 0; i < r.items.size(); ++i) sum += r.items[i].value;
                total = sum;
                do_not_optimize(total);
            }
            r.last = total;
        })
        .validate([](State& s) {
            const auto& r = s.fixture<Records<T>>();
            return r.last == r.expected();
        });
}

[[maybe_unused]] const bool registered = [] {
    register_struct_case<Natural>("struct/natural-16B");
    register_struct_case<Packed>("struct/packed-9B");
    return true;
}();

}  // namespace
