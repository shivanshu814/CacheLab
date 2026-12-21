#pragma once

#include <cstdint>
#include <ctime>

namespace cachelab {

// Monotonic nanoseconds, not adjusted by NTP.
inline std::uint64_t now_ns() noexcept {
#if defined(__APPLE__)
    return clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
#else
    timespec ts{};
    clock_gettime(CLOCK_MONOTONIC_RAW, &ts);
    return static_cast<std::uint64_t>(ts.tv_sec) * 1'000'000'000ULL + static_cast<std::uint64_t>(ts.tv_nsec);
#endif
}

// Smallest non-zero step between two consecutive clock reads.
std::uint64_t timer_resolution_ns();

// Median cost of one clock read.
double timer_overhead_ns();

}  // namespace cachelab
