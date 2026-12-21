// 04 branch prediction: what a conditional costs when the predictor can and cannot guess it.
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "cachelab/bench.hpp"
#include "cachelab/random.hpp"

using namespace cachelab;

namespace {

constexpr std::size_t kElements = 1 << 16;  // 64 KiB of bytes: in L1, so only the branch is measured

struct Data {
    std::vector<std::uint8_t> values;
    std::uint8_t threshold = 0;
    std::uint64_t expected = 0;  // sum over one pass of the values at or above the threshold
    std::uint64_t last = 0;
    std::uint64_t passes = 0;

    void finish() {
        expected = 0;
        for (const auto v : values) {
            if (v >= threshold) expected += v;
        }
    }
};

// `taken_pct` percent of the values pass the condition, in random order or sorted.
Data make_threshold_data(std::int64_t taken_pct, bool sorted) {
    Data d;
    d.values.resize(kElements);
    Rng rng(7);
    for (auto& v : d.values) v = static_cast<std::uint8_t>(rng.below(100) < static_cast<std::uint64_t>(taken_pct) ? 200 : 50);
    if (sorted) std::sort(d.values.begin(), d.values.end());
    d.threshold = 128;
    d.finish();
    return d;
}

// A random pattern of `period` outcomes, repeated to fill the array.
Data make_period_data(std::size_t period) {
    Data d;
    std::vector<std::uint8_t> pattern(period);
    Rng rng(11);
    for (auto& v : pattern) v = static_cast<std::uint8_t>(rng.below(2) == 1 ? 200 : 50);
    d.values.resize(kElements);
    for (std::size_t i = 0; i < kElements; ++i) d.values[i] = pattern[i % period];
    d.threshold = 128;
    d.finish();
    return d;
}

// The empty asm inside the branch stops the compiler from turning it into a select or vectorizing
// the loop, so the hardware really executes a conditional branch per element.
std::uint64_t branchy_pass(const Data& d) {
    std::uint64_t sum = 0;
    const std::uint8_t t = d.threshold;
    for (const std::uint8_t v : d.values) {
        if (v >= t) {
            sum += v;
            asm volatile("" : "+r"(sum));
        }
    }
    return sum;
}

// The same work with the condition turned into a mask: no branch to predict.
std::uint64_t branchless_pass(const Data& d) {
    std::uint64_t sum = 0;
    const std::uint8_t t = d.threshold;
    for (const std::uint8_t v : d.values) {
        const std::uint64_t mask = 0 - static_cast<std::uint64_t>(v >= t);
        sum += v & mask;
        asm volatile("" : "+r"(sum));
    }
    return sum;
}

// One op is one element; n is a multiple of kElements, so a run is whole passes.
template <std::uint64_t (*Pass)(const Data&)>
void run_passes(State& s, std::uint64_t n) {
    auto& d = s.fixture<Data>();
    const std::uint64_t passes = n / kElements;
    std::uint64_t sum = 0;
    for (std::uint64_t p = 0; p < passes; ++p) {
        sum = Pass(d);
        do_not_optimize(sum);
    }
    d.last = sum;
    d.passes += passes;
}

std::uint64_t pass_ops(const State&) { return kElements; }

bool check(State& s) {
    const auto& d = s.fixture<Data>();
    return d.passes > 0 && d.last == d.expected;
}

}  // namespace

CACHELAB_BENCH("threshold/branchy")
    .sweep("sorted", {0, 1})
    .sweep("taken_pct", linear_range(0, 100, 10))
    .counters({CounterGroup::core, CounterGroup::branch})
    .setup([](State& s) { s.emplace_fixture<Data>(make_threshold_data(s.param("taken_pct"), s.param("sorted") == 1)); })
    .ops_granularity(pass_ops)
    .run(run_passes<branchy_pass>)
    .validate(check);

CACHELAB_BENCH("threshold/branchless")
    .sweep("sorted", {0, 1})
    .sweep("taken_pct", linear_range(0, 100, 10))
    .counters({CounterGroup::core, CounterGroup::branch})
    .setup([](State& s) { s.emplace_fixture<Data>(make_threshold_data(s.param("taken_pct"), s.param("sorted") == 1)); })
    .ops_granularity(pass_ops)
    .run(run_passes<branchless_pass>)
    .validate(check);

// A random taken/not-taken pattern of `period` outcomes, repeated. Short periods are learned
// from branch history; once the period exceeds what the predictor can remember, it guesses.
CACHELAB_BENCH("pattern/period")
    .sweep("period", pow2_range(2, 1 << 15))
    .counters({CounterGroup::core, CounterGroup::branch})
    .setup([](State& s) { s.emplace_fixture<Data>(make_period_data(s.size_param("period"))); })
    .ops_granularity(pass_ops)
    .run(run_passes<branchy_pass>)
    .validate(check);
