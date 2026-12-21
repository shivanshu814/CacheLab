#include "cachelab/thread_pool.hpp"

#include <stdexcept>

namespace cachelab {

namespace {

constexpr int kSpinsBeforeBlocking = 20'000;

inline void cpu_relax() noexcept {
#if defined(__aarch64__)
    asm volatile("isb" ::: "memory");
#elif defined(__x86_64__)
    asm volatile("pause" ::: "memory");
#endif
}

}  // namespace

ThreadPool::ThreadPool(unsigned threads, Qos qos) : qos_(qos) {
    if (threads == 0) throw std::invalid_argument("a thread pool needs at least one thread");
    workers_.reserve(threads - 1);
    for (unsigned i = 1; i < threads; ++i) workers_.emplace_back(&ThreadPool::work, this, i);
}

ThreadPool::~ThreadPool() {
    stopping_.store(true, std::memory_order_relaxed);
    generation_.fetch_add(1, std::memory_order_release);
    generation_.notify_all();
    for (auto& w : workers_) w.join();
}

void ThreadPool::run(const std::function<void(unsigned)>& task) {
    if (!workers_.empty()) {
        task_ = &task;
        pending_.store(static_cast<unsigned>(workers_.size()), std::memory_order_relaxed);
        // Release publishes task_ and pending_ to workers that acquire the new generation.
        generation_.fetch_add(1, std::memory_order_release);
        generation_.notify_all();
    }
    task(0);
    // Acquire pairs with each worker's release decrement, so their writes are visible here.
    while (pending_.load(std::memory_order_acquire) != 0) cpu_relax();
}

void ThreadPool::work(unsigned index) {
    pin_current_thread(index);
    apply_qos(qos_);
    std::uint64_t seen = 0;
    while (true) {
        std::uint64_t current = generation_.load(std::memory_order_acquire);
        for (int spins = 0; current == seen; current = generation_.load(std::memory_order_acquire)) {
            if (++spins < kSpinsBeforeBlocking) {
                cpu_relax();
            } else {
                generation_.wait(seen, std::memory_order_acquire);
                spins = 0;
            }
        }
        seen = current;
        if (stopping_.load(std::memory_order_relaxed)) return;
        (*task_)(index);
        pending_.fetch_sub(1, std::memory_order_release);
    }
}

}  // namespace cachelab
