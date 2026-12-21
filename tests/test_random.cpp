#include <gtest/gtest.h>

#include <algorithm>
#include <numeric>
#include <stdexcept>
#include <vector>

#include "cachelab/random.hpp"

using cachelab::Rng;
using cachelab::sattolo_cycle;

TEST(Random, SameSeedSameSequence) {
    Rng a(42);
    Rng b(42);
    for (int i = 0; i < 1000; ++i) EXPECT_EQ(a.next(), b.next());
}

TEST(Random, DifferentSeedsDiffer) {
    Rng a(1);
    Rng b(2);
    EXPECT_NE(a.next(), b.next());
}

TEST(Random, BelowStaysInRangeAndCoversIt) {
    Rng rng(7);
    std::vector<int> seen(10, 0);
    for (int i = 0; i < 10'000; ++i) {
        const auto v = rng.below(10);
        ASSERT_LT(v, 10u);
        ++seen[v];
    }
    for (const int count : seen) EXPECT_GT(count, 800);
    EXPECT_EQ(rng.below(0), 0u);
    EXPECT_EQ(rng.below(1), 0u);
}

TEST(Random, UnitIsInTheHalfOpenInterval) {
    Rng rng(3);
    for (int i = 0; i < 10'000; ++i) {
        const double u = rng.unit();
        ASSERT_GE(u, 0.0);
        ASSERT_LT(u, 1.0);
    }
}

TEST(Random, ShuffleIsAPermutation) {
    Rng rng(9);
    std::vector<int> v(1000);
    std::iota(v.begin(), v.end(), 0);
    cachelab::shuffle(v.begin(), v.end(), rng);
    EXPECT_FALSE(std::is_sorted(v.begin(), v.end()));
    std::sort(v.begin(), v.end());
    for (int i = 0; i < 1000; ++i) EXPECT_EQ(v[static_cast<std::size_t>(i)], i);
}

class SattoloCycle : public ::testing::TestWithParam<std::size_t> {};

TEST_P(SattoloCycle, IsOneCycleThroughEverySlot) {
    const std::size_t n = GetParam();
    const auto next = sattolo_cycle(n, 1234);
    ASSERT_EQ(next.size(), n);
    std::vector<bool> visited(n, false);
    std::uint32_t i = 0;
    for (std::size_t step = 0; step < n; ++step) {
        ASSERT_FALSE(visited[i]) << "slot " << i << " revisited after " << step << " steps";
        visited[i] = true;
        i = next[i];
    }
    EXPECT_EQ(i, 0u);
    EXPECT_TRUE(std::all_of(visited.begin(), visited.end(), [](bool b) { return b; }));
}

INSTANTIATE_TEST_SUITE_P(Sizes, SattoloCycle, ::testing::Values(1, 2, 3, 17, 1024, 100'003));

TEST(Random, SattoloHasNoFixedPointsAndDependsOnSeed) {
    const auto a = sattolo_cycle(4096, 1);
    const auto b = sattolo_cycle(4096, 2);
    for (std::uint32_t i = 0; i < a.size(); ++i) EXPECT_NE(a[i], i);
    EXPECT_NE(a, b);
}

TEST(Random, SattoloRejectsEmpty) { EXPECT_THROW(sattolo_cycle(0, 1), std::invalid_argument); }
