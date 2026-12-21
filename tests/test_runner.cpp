#include <gtest/gtest.h>

#include <cstdint>
#include <vector>

#include "cachelab/bench.hpp"
#include "cachelab/runner.hpp"

using cachelab::detail::next_calibration_ops;

TEST(Calibration, GrowsByTheClampedFactor) {
    EXPECT_EQ(next_calibration_ops(100, 1'000, 1'000'000, 1, 1u << 30), 1600u);  // factor capped at 16
    EXPECT_EQ(next_calibration_ops(100, 900'000, 1'000'000, 1, 1u << 30), 200u);  // factor floored at 2
    EXPECT_EQ(next_calibration_ops(100, 250'000, 1'000'000, 1, 1u << 30), 500u);
    EXPECT_EQ(next_calibration_ops(100, 0, 1'000'000, 1, 1u << 30), 1600u);
}

TEST(Calibration, StaysOnMultiplesOfTheGranularity) {
    EXPECT_EQ(next_calibration_ops(1000, 600'000, 1'000'000, 1000, 1u << 30), 3000u);
    EXPECT_EQ(next_calibration_ops(3, 250'000, 1'000'000, 3, 1u << 30), 15u);
    for (std::uint64_t dt : {1u, 1000u, 123'457u, 999'999u}) {
        EXPECT_EQ(next_calibration_ops(4096, dt, 1'000'000, 4096, 1u << 30) % 4096, 0u) << dt;
    }
}

TEST(Calibration, CapsAtTheLargestMultipleOfGranularityWithinMaxOps) {
    EXPECT_EQ(next_calibration_ops(500, 1, 1'000'000, 1, 1000), 1000u);
    EXPECT_EQ(next_calibration_ops(300, 1, 1'000'000, 300, 1000), 900u);
    EXPECT_EQ(next_calibration_ops(300, 1, 1'000'000, 300, 100), 300u);  // never below one unit
    EXPECT_EQ(next_calibration_ops(10, 1, 1'000'000, 0, 1u << 30), 160u);  // 0 behaves as 1
}

namespace {

constexpr std::uint64_t kUnit = 777;
std::vector<std::uint64_t> seen;

[[maybe_unused]] const bool registered = [] {
    cachelab::Registry::add("test_runner", "granular")
        .ops_granularity([](const cachelab::State&) { return kUnit; })
        .run([](cachelab::State&, std::uint64_t n) {
            seen.push_back(n);
            volatile std::uint64_t sink = 0;
            for (std::uint64_t i = 0; i < n; ++i) sink = sink + i;
        });
    return true;
}();

}  // namespace

TEST(Runner, EveryRunGetsAMultipleOfTheGranularity) {
    cachelab::RunOptions o;
    o.filter = "^test_runner/granular$";
    o.quick = true;
    o.counter_backend = "none";
    seen.clear();
    ASSERT_EQ(cachelab::run(o), 0);
    ASSERT_FALSE(seen.empty());
    for (const std::uint64_t n : seen) {
        EXPECT_GE(n, kUnit);
        EXPECT_EQ(n % kUnit, 0u) << n;
    }
}
