#include <gtest/gtest.h>

#include <string>

#include "cachelab/counters.hpp"

using namespace cachelab;

TEST(Counters, GroupNamesRoundTrip) {
    for (const auto g : {CounterGroup::core, CounterGroup::branch, CounterGroup::l1d, CounterGroup::llc,
                         CounterGroup::mem}) {
        EXPECT_EQ(parse_counter_group(to_string(g)), g);
    }
    EXPECT_FALSE(parse_counter_group("cache").has_value());
}

TEST(Counters, NoneGivesTheNullBackendWithAReason) {
    std::string reason;
    const auto backend = make_counter_backend("none", reason);
    ASSERT_NE(backend, nullptr);
    EXPECT_EQ(backend->name(), "unavailable");
    EXPECT_FALSE(reason.empty());
    EXPECT_FALSE(backend->configure(CounterGroup::core));
    EXPECT_TRUE(backend->read().empty());
}

// Without root or a PMU this exercises the fallback; with them it checks real counts.
TEST(Counters, AutoEitherCountsOrExplainsWhyNot) {
    std::string reason;
    auto backend = make_counter_backend("auto", reason);
    ASSERT_NE(backend, nullptr);
    if (backend->name() == "unavailable") {
        EXPECT_FALSE(reason.empty());
        GTEST_SKIP() << reason;
    }
    ASSERT_TRUE(backend->configure(CounterGroup::core));
    backend->start();
    volatile std::uint64_t sink = 0;
    for (std::uint64_t i = 0; i < 1'000'000; ++i) sink = sink + i;
    backend->stop();
    const auto values = backend->read();
    ASSERT_GE(values.size(), 2u);
    EXPECT_EQ(values[0].first, "cycles");
    EXPECT_GT(values[0].second, 100'000u);
    EXPECT_EQ(values[1].first, "instructions");
    EXPECT_GT(values[1].second, 1'000'000u);
}
