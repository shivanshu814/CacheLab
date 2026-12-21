#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace cachelab {

// A set of events small enough to count at once without multiplexing.
enum class CounterGroup { core, branch, l1d, llc, mem };

std::string_view to_string(CounterGroup group) noexcept;
std::optional<CounterGroup> parse_counter_group(std::string_view name) noexcept;

using CounterValues = std::vector<std::pair<std::string, std::uint64_t>>;

// Counts events on the calling thread between start() and stop().
class CounterBackend {
public:
    virtual ~CounterBackend() = default;
    virtual std::string_view name() const noexcept = 0;
    // False when this backend cannot count the group on this machine.
    virtual bool configure(CounterGroup group) = 0;
    virtual void start() = 0;
    virtual void stop() = 0;
    // Totals between the last start() and stop(), in a fixed order per configured group.
    virtual CounterValues read() = 0;
};

class NullCounters final : public CounterBackend {
public:
    std::string_view name() const noexcept override { return "unavailable"; }
    bool configure(CounterGroup) override { return false; }
    void start() override {}
    void stop() override {}
    CounterValues read() override { return {}; }
};

// preference: "auto", "kperf", "perf" or "none". Falls back to NullCounters and explains why in
// `reason` when the preferred backend cannot be used.
std::unique_ptr<CounterBackend> make_counter_backend(std::string_view preference, std::string& reason);

}  // namespace cachelab
