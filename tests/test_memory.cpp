#include <gtest/gtest.h>

#include <cstdint>
#include <stdexcept>
#include <utility>

#include "cachelab/memory.hpp"

using cachelab::AlignedBuffer;

TEST(Memory, PageSizeIsAPowerOfTwo) {
    const auto p = cachelab::page_size();
    EXPECT_GE(p, 4096u);
    EXPECT_EQ(p & (p - 1), 0u);
}

TEST(Memory, CacheLineIsAPowerOfTwo) {
    const auto line = cachelab::cache_line_size();
    EXPECT_GE(line, 32u);
    EXPECT_LE(line, 256u);
    EXPECT_EQ(line & (line - 1), 0u);
}

TEST(Memory, DefaultAlignmentIsThePage) {
    AlignedBuffer<std::uint64_t> buf(1000);
    EXPECT_EQ(reinterpret_cast<std::uintptr_t>(buf.data()) % cachelab::page_size(), 0u);
    EXPECT_EQ(buf.size(), 1000u);
    EXPECT_EQ(buf.bytes(), 8000u);
}

TEST(Memory, RequestedAlignmentIsHonoured) {
    for (const std::size_t align : {64u, 128u, 256u, 4096u, 65536u}) {
        AlignedBuffer<char> buf(100, align);
        EXPECT_EQ(reinterpret_cast<std::uintptr_t>(buf.data()) % align, 0u) << align;
    }
}

TEST(Memory, ElementsStartZeroed) {
    AlignedBuffer<int> buf(4096, 64);
    for (std::size_t i = 0; i < buf.size(); ++i) ASSERT_EQ(buf[i], 0);
}

TEST(Memory, BadAlignmentIsRejected) {
    EXPECT_THROW(AlignedBuffer<int>(10, 3), std::invalid_argument);
    EXPECT_THROW(AlignedBuffer<int>(10, 2), std::invalid_argument);
}

TEST(Memory, MoveTransfersOwnership) {
    AlignedBuffer<int> a(16, 64);
    a[3] = 7;
    int* p = a.data();
    AlignedBuffer<int> b(std::move(a));
    EXPECT_EQ(b.data(), p);
    EXPECT_EQ(b[3], 7);
    EXPECT_EQ(a.data(), nullptr);  // NOLINT(bugprone-use-after-move)
    EXPECT_EQ(a.size(), 0u);
    a = std::move(b);
    EXPECT_EQ(a.data(), p);
}

TEST(Memory, ZeroCountIsEmpty) {
    AlignedBuffer<int> buf(0, 64);
    EXPECT_EQ(buf.data(), nullptr);
    EXPECT_EQ(buf.size(), 0u);
}
