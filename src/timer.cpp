#include "cachelab/timer.hpp"

#include <algorithm>
#include <array>

#include "cachelab/stats.hpp"

namespace cachelab {

std::uint64_t timer_resolution_ns() {
    std::uint64_t best = UINT64_MAX;
    for (int i = 0; i < 1000; ++i) {
        const std::uint64_t a = now_ns();
        std::uint64_t b = now_ns();
        while (b == a) b = now_ns();
        best = std::min(best, b - a);
    }
    return best;
}

double timer_overhead_ns() {
    constexpr int kReads = 10'000;
    std::array<double, 15> samples{};
    for (auto& s : samples) {
        const std::uint64_t start = now_ns();
        for (int i = 0; i < kReads; ++i) (void)now_ns();
        s = static_cast<double>(now_ns() - start) / kReads;
    }
    return median_of(samples);
}

}  // namespace cachelab
