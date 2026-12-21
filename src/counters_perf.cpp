// Linux PMU access through perf_event_open: one event group per counter group, read atomically.
#include <linux/perf_event.h>
#include <sys/ioctl.h>
#include <sys/syscall.h>
#include <unistd.h>

#include <cerrno>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "cachelab/counters.hpp"

namespace cachelab {

namespace {

struct EventSpec {
    const char* key;
    std::uint32_t type;
    std::uint64_t config;
};

constexpr std::uint64_t cache_event(std::uint64_t cache, std::uint64_t op, std::uint64_t result) {
    return cache | (op << 8) | (result << 16);
}

std::vector<EventSpec> events_for(CounterGroup group) {
    const EventSpec cycles{"cycles", PERF_TYPE_HARDWARE, PERF_COUNT_HW_CPU_CYCLES};
    const EventSpec instructions{"instructions", PERF_TYPE_HARDWARE, PERF_COUNT_HW_INSTRUCTIONS};
    const EventSpec l1d_load_misses{
        "l1d_load_misses", PERF_TYPE_HW_CACHE,
        cache_event(PERF_COUNT_HW_CACHE_L1D, PERF_COUNT_HW_CACHE_OP_READ, PERF_COUNT_HW_CACHE_RESULT_MISS)};
    switch (group) {
        case CounterGroup::core: return {cycles, instructions};
        case CounterGroup::branch:
            return {cycles, instructions, {"branches", PERF_TYPE_HARDWARE, PERF_COUNT_HW_BRANCH_INSTRUCTIONS},
                    {"branch_misses", PERF_TYPE_HARDWARE, PERF_COUNT_HW_BRANCH_MISSES}};
        case CounterGroup::l1d:
            return {cycles, l1d_load_misses,
                    {"dtlb_misses", PERF_TYPE_HW_CACHE,
                     cache_event(PERF_COUNT_HW_CACHE_DTLB, PERF_COUNT_HW_CACHE_OP_READ, PERF_COUNT_HW_CACHE_RESULT_MISS)}};
        case CounterGroup::llc:
            return {cycles,
                    {"llc_load_misses", PERF_TYPE_HW_CACHE,
                     cache_event(PERF_COUNT_HW_CACHE_LL, PERF_COUNT_HW_CACHE_OP_READ, PERF_COUNT_HW_CACHE_RESULT_MISS)},
                    {"llc_misses", PERF_TYPE_HARDWARE, PERF_COUNT_HW_CACHE_MISSES}};
        case CounterGroup::mem:
            return {cycles, instructions, l1d_load_misses,
                    {"l1d_store_misses", PERF_TYPE_HW_CACHE,
                     cache_event(PERF_COUNT_HW_CACHE_L1D, PERF_COUNT_HW_CACHE_OP_WRITE, PERF_COUNT_HW_CACHE_RESULT_MISS)}};
    }
    return {cycles};
}

int open_event(const EventSpec& spec, int group_fd) {
    perf_event_attr attr{};
    attr.size = sizeof attr;
    attr.type = spec.type;
    attr.config = spec.config;
    attr.disabled = group_fd == -1 ? 1 : 0;
    attr.exclude_kernel = 1;
    attr.exclude_hv = 1;
    attr.read_format = PERF_FORMAT_GROUP | PERF_FORMAT_TOTAL_TIME_ENABLED | PERF_FORMAT_TOTAL_TIME_RUNNING;
    return static_cast<int>(syscall(SYS_perf_event_open, &attr, 0, -1, group_fd, 0));
}

class PerfCounters final : public CounterBackend {
public:
    ~PerfCounters() override { close_all(); }

    std::string_view name() const noexcept override { return "perf_event"; }

    bool configure(CounterGroup group) override {
        close_all();
        for (const auto& spec : events_for(group)) {
            const int fd = open_event(spec, fds_.empty() ? -1 : fds_.front());
            if (fd < 0) {
                if (fds_.empty()) return false;
                continue;
            }
            fds_.push_back(fd);
            names_.emplace_back(spec.key);
        }
        return fds_.size() >= 2;
    }

    void start() override {
        ioctl(fds_.front(), PERF_EVENT_IOC_RESET, PERF_IOC_FLAG_GROUP);
        ioctl(fds_.front(), PERF_EVENT_IOC_ENABLE, PERF_IOC_FLAG_GROUP);
    }

    void stop() override { ioctl(fds_.front(), PERF_EVENT_IOC_DISABLE, PERF_IOC_FLAG_GROUP); }

    // Scales by enabled/running time if the kernel had to multiplex the group.
    CounterValues read() override {
        std::vector<std::uint64_t> buf(3 + names_.size());
        CounterValues out;
        const auto bytes = static_cast<ssize_t>(buf.size() * sizeof(std::uint64_t));
        if (::read(fds_.front(), buf.data(), buf.size() * sizeof(std::uint64_t)) != bytes) return out;
        const std::uint64_t enabled = buf[1];
        const std::uint64_t running = buf[2];
        for (std::size_t i = 0; i < names_.size() && i < buf[0]; ++i) {
            std::uint64_t v = buf[3 + i];
            if (running > 0 && running < enabled) {
                v = static_cast<std::uint64_t>(static_cast<double>(v) * static_cast<double>(enabled) /
                                               static_cast<double>(running));
            }
            out.emplace_back(names_[i], v);
        }
        return out;
    }

private:
    void close_all() {
        for (const int fd : fds_) close(fd);
        fds_.clear();
        names_.clear();
    }

    std::vector<int> fds_;
    std::vector<std::string> names_;
};

}  // namespace

std::unique_ptr<CounterBackend> make_platform_counters(std::string_view preference, std::string& reason) {
    if (preference == "kperf") {
        reason = "kperf is macOS only";
        return nullptr;
    }
    const int probe = open_event({"cycles", PERF_TYPE_HARDWARE, PERF_COUNT_HW_CPU_CYCLES}, -1);
    if (probe < 0) {
        reason = std::string("perf_event_open failed: ") + std::strerror(errno) +
                 " (check /proc/sys/kernel/perf_event_paranoid, or the VM may not expose a PMU)";
        return nullptr;
    }
    close(probe);
    return std::make_unique<PerfCounters>();
}

}  // namespace cachelab
