#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "cachelab/counters.hpp"
#include "cachelab/placement.hpp"

namespace cachelab {

struct RunOptions {
    std::string filter;                  // regex searched in "experiment/case"; empty matches all
    int reps = 15;
    double min_time_ms = 50;
    double noise_threshold = 0.03;       // robust CV above this marks a result noisy
    bool counters_auto = true;           // use each case's own groups
    std::vector<CounterGroup> counter_groups;
    std::string counter_backend = "auto";
    bool quick = false;                  // first two sweep points, few reps: a smoke test
    bool validate = false;
    bool list = false;
    std::string out_path;                // JSON Lines; empty writes none
    std::string machine_id;
    Qos qos = Qos::interactive;
};

struct CliResult {
    RunOptions options;
    bool help = false;
    std::string error;
};

CliResult parse_cli(const std::vector<std::string_view>& args);
std::string_view cli_usage() noexcept;

// Runs every matching case and returns the process exit code.
int run(const RunOptions& options);

namespace detail {

// The next n to try while calibrating, after n ops took elapsed_ns: grown towards min_time_ns by
// a factor clamped to [2, 16], rounded up to a multiple of granularity, and capped at the largest
// multiple of granularity not above max_ops (never below one granularity).
std::uint64_t next_calibration_ops(std::uint64_t n, std::uint64_t elapsed_ns, std::uint64_t min_time_ns,
                                   std::uint64_t granularity, std::uint64_t max_ops);

}  // namespace detail

}  // namespace cachelab
