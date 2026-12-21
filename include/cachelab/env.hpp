#pragma once

#include <cstdint>
#include <string>

#include "cachelab/json.hpp"

namespace cachelab {

// The machine and build a result came from. Collected at run time, never typed by hand.
struct Environment {
    std::string machine_id;
    std::string cpu;
    std::string arch;
    unsigned logical_cpus = 0;
    unsigned p_cores = 0;
    unsigned e_cores = 0;
    std::uint64_t l1d_bytes = 0;
    std::uint64_t l2_bytes = 0;
    std::uint64_t l3_bytes = 0;
    std::uint64_t line_bytes = 0;
    std::uint64_t page_bytes = 0;
    std::uint64_t memory_bytes = 0;
    std::string os;
    std::string kernel;
    std::string power;
    std::string compiler;
    std::string flags;
    std::string variant;
    std::string build_type;
    std::string git;
    bool dirty = false;
    std::string counters;
    std::string qos;
    std::uint64_t timer_resolution_ns = 0;
    double timer_overhead_ns = 0;
    std::string timestamp;
};

// Fills everything except counters and qos, which the runner knows.
Environment capture_environment();

// "Apple M1 Pro" with 32 GiB becomes "apple-m1-pro-32g".
std::string make_machine_id(const std::string& cpu, std::uint64_t memory_bytes);

JsonObject to_json(const Environment& env);

}  // namespace cachelab
