#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <stdexcept>
#include <thread>
#include <vector>

#include "cachelab/thread_pool.hpp"

using cachelab::ThreadPool;

TEST(ThreadPool, RunsTheTaskOnceOnEveryThread) {
    for (const unsigned threads : {1u, 2u, 4u, 8u}) {
        ThreadPool pool(threads);
        EXPECT_EQ(pool.size(), threads);
        std::vector<std::atomic<int>> hits(threads);
        pool.run([&](unsigned i) { hits[i].fetch_add(1, std::memory_order_relaxed); });
        for (unsigned i = 0; i < threads; ++i) EXPECT_EQ(hits[i].load(), 1) << i;
    }
}

TEST(ThreadPool, WritesFromWorkersAreVisibleAfterRun) {
    ThreadPool pool(4);
    std::vector<std::uint64_t> out(4, 0);
    for (std::uint64_t round = 1; round <= 1000; ++round) {
        pool.run([&](unsigned i) { out[i] = round * (i + 1); });
        for (unsigned i = 0; i < 4; ++i) ASSERT_EQ(out[i], round * (i + 1));
    }
}

TEST(ThreadPool, SurvivesIdlePeriodsLongerThanTheSpin) {
    ThreadPool pool(3);
    std::atomic<int> total{0};
    for (int round = 0; round < 5; ++round) {
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        pool.run([&](unsigned) { total.fetch_add(1); });
    }
    EXPECT_EQ(total.load(), 15);
}

TEST(ThreadPool, ZeroThreadsIsRejected) { EXPECT_THROW(ThreadPool(0), std::invalid_argument); }
