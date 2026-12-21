#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <thread>
#include <vector>

#include "cachelab/placement.hpp"

namespace cachelab {

// Persistent workers for multi-threaded cases. run() executes a task on every thread, the caller
// included as index 0, and returns once all have finished; starting a task costs an atomic store
// and a wake-up, not a thread creation. Workers spin briefly, then block, between tasks.
class ThreadPool {
public:
    // Worker i is pinned to CPU i where pinning exists (Linux); on macOS every thread gets `qos`.
    explicit ThreadPool(unsigned threads, Qos qos = Qos::interactive);
    ~ThreadPool();

    ThreadPool(const ThreadPool&) = delete;
    ThreadPool& operator=(const ThreadPool&) = delete;

    void run(const std::function<void(unsigned index)>& task);
    unsigned size() const noexcept { return static_cast<unsigned>(workers_.size()) + 1; }

private:
    void work(unsigned index);

    Qos qos_;
    std::vector<std::thread> workers_;
    const std::function<void(unsigned)>* task_ = nullptr;
    alignas(128) std::atomic<std::uint64_t> generation_{0};
    alignas(128) std::atomic<unsigned> pending_{0};
    alignas(128) std::atomic<bool> stopping_{false};
};

}  // namespace cachelab
