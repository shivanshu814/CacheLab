#include <gtest/gtest.h>

#include <stdexcept>

#include "cachelab/bench.hpp"
#include "cachelab/env.hpp"

using namespace cachelab;

TEST(Bench, Pow2RangeIsInclusiveAndValidated) {
    EXPECT_EQ(pow2_range(4, 32), (std::vector<std::int64_t>{4, 8, 16, 32}));
    EXPECT_EQ(pow2_range(4, 40), (std::vector<std::int64_t>{4, 8, 16, 32}));
    EXPECT_EQ(pow2_range(1_KiB, 1_KiB), (std::vector<std::int64_t>{1024}));
    EXPECT_EQ(pow2_range(1_GiB, 4_GiB).back(), 4_GiB);
    EXPECT_THROW(pow2_range(0, 8), std::invalid_argument);
    EXPECT_THROW(pow2_range(16, 8), std::invalid_argument);
}

TEST(Bench, LinearRangeStopsAtHi) {
    EXPECT_EQ(linear_range(0, 10, 5), (std::vector<std::int64_t>{0, 5, 10}));
    EXPECT_EQ(linear_range(1, 10, 4), (std::vector<std::int64_t>{1, 5, 9}));
    EXPECT_THROW(linear_range(0, 10, 0), std::invalid_argument);
}

TEST(Bench, PointsAreTheCartesianProductFirstSweepSlowest) {
    Case c("exp", "case");
    c.sweep("a", {1, 2}).sweep("b", {10, 20, 30});
    const auto p = c.points();
    ASSERT_EQ(p.size(), 6u);
    EXPECT_EQ(p[0], (Params{{"a", 1}, {"b", 10}}));
    EXPECT_EQ(p[2], (Params{{"a", 1}, {"b", 30}}));
    EXPECT_EQ(p[3], (Params{{"a", 2}, {"b", 10}}));
}

TEST(Bench, NoSweepIsOnePoint) {
    Case c("exp", "case");
    EXPECT_EQ(c.points().size(), 1u);
}

TEST(Bench, SweepRejectsEmptyAndDuplicate) {
    Case c("exp", "case");
    EXPECT_THROW(c.sweep("a", {}), std::invalid_argument);
    c.sweep("a", {1});
    EXPECT_THROW(c.sweep("a", {2}), std::invalid_argument);
}

TEST(Bench, StateParamsAndFixtures) {
    State s(Params{{"bytes", 4096}, {"neg", -1}});
    EXPECT_EQ(s.param("bytes"), 4096);
    EXPECT_EQ(s.size_param("bytes"), 4096u);
    EXPECT_THROW(s.param("missing"), std::out_of_range);
    EXPECT_THROW(s.size_param("neg"), std::out_of_range);
    EXPECT_THROW(s.fixture<int>(), std::logic_error);
    s.emplace_fixture<std::vector<int>>(3, 7);
    EXPECT_EQ(s.fixture<std::vector<int>>().at(2), 7);
    EXPECT_THROW(s.fixture<int>(), std::logic_error);
    s.reset_fixture();
    EXPECT_THROW(s.fixture<std::vector<int>>(), std::logic_error);
}

TEST(Bench, RegistryRejectsDuplicates) {
    Registry::add("test_exp", "unique-case");
    EXPECT_THROW(Registry::add("test_exp", "unique-case"), std::logic_error);
}

TEST(Env, MachineIdIsASlugWithMemory) {
    EXPECT_EQ(make_machine_id("Apple M1 Pro", 32ULL << 30), "apple-m1-pro-32g");
    EXPECT_EQ(make_machine_id("Intel(R) Xeon(R) Platinum 8370C CPU @ 2.80GHz", 16ULL << 30),
              "intel-r-xeon-r-platinum-8370c-cpu-2-80ghz-16g");
    EXPECT_EQ(make_machine_id("", 0), "unknown");
}

TEST(Env, CaptureFillsTheBasics) {
    const auto env = capture_environment();
    EXPECT_FALSE(env.cpu.empty());
    EXPECT_GT(env.logical_cpus, 0u);
    EXPECT_GT(env.page_bytes, 0u);
    EXPECT_GT(env.memory_bytes, 0u);
    EXPECT_FALSE(env.compiler.empty());
    EXPECT_FALSE(env.variant.empty());
    EXPECT_EQ(env.timestamp.size(), 20u);
    const auto json = to_json(env).str();
    EXPECT_NE(json.find(R"("type":"env")"), std::string::npos);
}
