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

}  // namespace cachelab
