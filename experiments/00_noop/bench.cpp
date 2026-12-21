// Calibration cases: what the harness itself costs. Every other result should sit well above these.
#include <cstdint>

#include "cachelab/bench.hpp"
#include "cachelab/timer.hpp"

using namespace cachelab;

CACHELAB_BENCH("empty-loop").run([](State&, std::uint64_t n) {
    for (std::uint64_t k = 0; k < n; ++k) do_not_optimize(k);
});

CACHELAB_BENCH("clock-read").run([](State&, std::uint64_t n) {
    std::uint64_t sink = 0;
    for (std::uint64_t k = 0; k < n; ++k) sink += now_ns();
    do_not_optimize(sink);
});

namespace {

struct Counter {
    std::uint64_t value = 0;
    std::uint64_t ops = 0;
};

}  // namespace

// A dependent add chain: one op is one cycle of latency on every modern core, so ns/op shows the
// clock period the core really ran at.
CACHELAB_BENCH("add-chain")
    .setup([](State& s) { s.emplace_fixture<Counter>(); })
    .run([](State& s, std::uint64_t n) {
        auto& c = s.fixture<Counter>();
        std::uint64_t v = c.value;
        for (std::uint64_t k = 0; k < n; ++k) {
            v += 1;
            do_not_optimize(v);
        }
        c.value = v;
        c.ops += n;
    })
    .validate([](State& s) {
        const auto& c = s.fixture<Counter>();
        return c.value == c.ops;
    });
