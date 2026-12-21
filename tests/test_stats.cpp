#include <gtest/gtest.h>

#include <stdexcept>
#include <vector>

#include "cachelab/stats.hpp"

using cachelab::summarize;

TEST(Stats, OddCountMedianIsTheMiddleValue) {
    const std::vector<double> v{5, 1, 3};
    const auto s = summarize(v);
    EXPECT_EQ(s.count, 3u);
    EXPECT_DOUBLE_EQ(s.median, 3);
    EXPECT_DOUBLE_EQ(s.min, 1);
    EXPECT_DOUBLE_EQ(s.max, 5);
    EXPECT_DOUBLE_EQ(s.mean, 3);
}

TEST(Stats, EvenCountMedianAveragesTheMiddlePair) {
    const std::vector<double> v{4, 1, 3, 2};
    EXPECT_DOUBLE_EQ(summarize(v).median, 2.5);
}

TEST(Stats, MadIgnoresASingleOutlier) {
    const std::vector<double> v{10, 10, 10, 11, 9, 1000};
    const auto s = summarize(v);
    EXPECT_DOUBLE_EQ(s.median, 10);
    EXPECT_DOUBLE_EQ(s.mad, 0.5);
    EXPECT_LT(s.rcv, 0.08);
    EXPECT_GT(s.cv, 1.0);
}

TEST(Stats, ConstantSamplesHaveNoSpread) {
    const std::vector<double> v(7, 4.2);
    const auto s = summarize(v);
    EXPECT_DOUBLE_EQ(s.mad, 0);
    EXPECT_DOUBLE_EQ(s.cv, 0);
    EXPECT_DOUBLE_EQ(s.rcv, 0);
}

TEST(Stats, SingleSampleIsItsOwnSummary) {
    const std::vector<double> v{7};
    const auto s = summarize(v);
    EXPECT_DOUBLE_EQ(s.median, 7);
    EXPECT_DOUBLE_EQ(s.cv, 0);
}

TEST(Stats, CvUsesTheSampleStandardDeviation) {
    const std::vector<double> v{2, 4, 4, 4, 5, 5, 7, 9};
    EXPECT_NEAR(summarize(v).cv, 2.138 / 5.0, 1e-3);
}

TEST(Stats, EmptyInputIsRejected) {
    const std::vector<double> v;
    EXPECT_THROW(summarize(v), std::invalid_argument);
    EXPECT_THROW(cachelab::median_of(v), std::invalid_argument);
}
