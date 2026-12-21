#include <gtest/gtest.h>

#include <cstdint>
#include <limits>

#include "cachelab/json.hpp"

using cachelab::JsonObject;

TEST(Json, EscapesQuotesBackslashesAndControlCharacters) {
    EXPECT_EQ(cachelab::json_escape("a\"b\\c\nd\te\x01"), R"("a\"b\\c\nd\te\u0001")");
}

TEST(Json, KeepsInsertionOrder) {
    JsonObject o;
    o.add("b", 1).add("a", "x").add("c", true);
    EXPECT_EQ(o.str(), R"({"b":1,"a":"x","c":true})");
}

TEST(Json, NumbersRoundTripAndNonFiniteBecomesNull) {
    EXPECT_EQ(cachelab::json_number(1.25), "1.25");
    EXPECT_EQ(cachelab::json_number(0.1), "0.1");
    EXPECT_EQ(cachelab::json_number(std::numeric_limits<double>::infinity()), "null");
    EXPECT_EQ(cachelab::json_number(std::numeric_limits<double>::quiet_NaN()), "null");
}

TEST(Json, IntegersAreExact) {
    JsonObject o;
    o.add("u", std::numeric_limits<std::uint64_t>::max()).add("i", std::int64_t{-5});
    EXPECT_EQ(o.str(), R"({"u":18446744073709551615,"i":-5})");
}

TEST(Json, NestsObjectsAndNull) {
    JsonObject inner;
    inner.add("bytes", 4096);
    JsonObject o;
    o.add("params", inner).add_null("counters");
    EXPECT_EQ(o.str(), R"({"params":{"bytes":4096},"counters":null})");
    EXPECT_EQ(JsonObject{}.str(), "{}");
}
