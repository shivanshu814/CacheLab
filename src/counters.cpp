#include "cachelab/counters.hpp"

namespace cachelab {

std::string_view to_string(CounterGroup group) noexcept {
    switch (group) {
        case CounterGroup::core: return "core";
        case CounterGroup::branch: return "branch";
        case CounterGroup::l1d: return "l1d";
        case CounterGroup::llc: return "llc";
        case CounterGroup::mem: return "mem";
    }
    return "unknown";
}

std::optional<CounterGroup> parse_counter_group(std::string_view name) noexcept {
    for (const auto g : {CounterGroup::core, CounterGroup::branch, CounterGroup::l1d, CounterGroup::llc,
                         CounterGroup::mem}) {
        if (to_string(g) == name) return g;
    }
    return std::nullopt;
}

std::unique_ptr<CounterBackend> make_platform_counters(std::string_view preference, std::string& reason);

std::unique_ptr<CounterBackend> make_counter_backend(std::string_view preference, std::string& reason) {
    if (preference == "none") {
        reason = "disabled with --counter-backend none";
        return std::make_unique<NullCounters>();
    }
    if (auto backend = make_platform_counters(preference, reason)) return backend;
    return std::make_unique<NullCounters>();
}

}  // namespace cachelab
