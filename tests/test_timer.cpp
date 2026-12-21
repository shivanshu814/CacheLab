#include <gtest/gtest.h>

#include "cachelab/timer.hpp"

TEST(Timer, IsMonotonic) {
    std::uint64_t prev = cachelab::now_ns();
    for (int i = 0; i < 100'000; ++i) {
        const std::uint64_t t = cachelab::now_ns();
        ASSERT_GE(t, prev);
        prev = t;
    }
}

TEST(Timer, ResolutionAndOverheadAreSane) {
    const auto res = cachelab::timer_resolution_ns();
    EXPECT_GT(res, 0u);
    EXPECT_LT(res, 1'000'000u);
    const double overhead = cachelab::timer_overhead_ns();
    EXPECT_GT(overhead, 0.0);
    EXPECT_LT(overhead, 10'000.0);
}
