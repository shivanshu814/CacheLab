#include <gtest/gtest.h>

#include "cachelab/runner.hpp"

using cachelab::parse_cli;

namespace {

cachelab::CliResult parse(std::initializer_list<std::string_view> args) { return parse_cli(std::vector(args)); }

}  // namespace

TEST(Cli, DefaultsMatchTheDesign) {
    const auto r = parse({});
    EXPECT_TRUE(r.error.empty());
    EXPECT_EQ(r.options.reps, 15);
    EXPECT_DOUBLE_EQ(r.options.min_time_ms, 50);
    EXPECT_DOUBLE_EQ(r.options.noise_threshold, 0.03);
    EXPECT_TRUE(r.options.counters_auto);
    EXPECT_EQ(r.options.qos, cachelab::Qos::interactive);
}

TEST(Cli, ParsesSeparateAndInlineValues) {
    const auto r = parse({"--reps", "7", "--min-time-ms=2.5", "--filter", "cache/.*", "--out=x.jsonl", "--quick"});
    ASSERT_TRUE(r.error.empty()) << r.error;
    EXPECT_EQ(r.options.reps, 7);
    EXPECT_DOUBLE_EQ(r.options.min_time_ms, 2.5);
    EXPECT_EQ(r.options.filter, "cache/.*");
    EXPECT_EQ(r.options.out_path, "x.jsonl");
    EXPECT_TRUE(r.options.quick);
}

TEST(Cli, CounterGroups) {
    auto r = parse({"--counters", "core,branch"});
    ASSERT_TRUE(r.error.empty());
    EXPECT_FALSE(r.options.counters_auto);
    ASSERT_EQ(r.options.counter_groups.size(), 2u);
    EXPECT_EQ(r.options.counter_groups[1], cachelab::CounterGroup::branch);

    r = parse({"--counters", "none"});
    EXPECT_FALSE(r.options.counters_auto);
    EXPECT_TRUE(r.options.counter_groups.empty());

    EXPECT_FALSE(parse({"--counters", "core,bogus"}).error.empty());
    EXPECT_FALSE(parse({"--counters", "core,"}).error.empty());
}

TEST(Cli, RejectsBadInput) {
    EXPECT_FALSE(parse({"--reps", "0"}).error.empty());
    EXPECT_FALSE(parse({"--reps", "3x"}).error.empty());
    EXPECT_FALSE(parse({"--min-time-ms", "-1"}).error.empty());
    EXPECT_FALSE(parse({"--min-time-ms", "nan"}).error.empty());
    EXPECT_FALSE(parse({"--filter", "("}).error.empty());
    EXPECT_FALSE(parse({"--qos", "turbo"}).error.empty());
    EXPECT_FALSE(parse({"--counter-backend", "pmu"}).error.empty());
    EXPECT_FALSE(parse({"--reps"}).error.empty());
    EXPECT_FALSE(parse({"--quick=1"}).error.empty());
    EXPECT_FALSE(parse({"--out="}).error.empty());
    EXPECT_FALSE(parse({"--whatever"}).error.empty());
}

TEST(Cli, Help) { EXPECT_TRUE(parse({"--help"}).help); }
