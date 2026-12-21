#include "cachelab/counters.hpp"

namespace cachelab {

// Used on platforms without a counter backend.
std::unique_ptr<CounterBackend> make_platform_counters(std::string_view, std::string& reason) {
    reason = "no hardware counter backend on this platform";
    return nullptr;
}

}  // namespace cachelab
