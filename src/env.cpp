#include "cachelab/env.hpp"

#include <cctype>
#include <ctime>

#include "cachelab/build_info.hpp"
#include "cachelab/memory.hpp"
#include "cachelab/placement.hpp"
#include "cachelab/timer.hpp"

namespace cachelab {

void fill_platform(Environment& env);

namespace {

std::string utc_timestamp() {
    const std::time_t now = std::time(nullptr);
    std::tm tm{};
    gmtime_r(&now, &tm);
    char buf[32];
    std::strftime(buf, sizeof buf, "%Y-%m-%dT%H:%M:%SZ", &tm);
    return buf;
}

}  // namespace

std::string make_machine_id(const std::string& cpu, std::uint64_t memory_bytes) {
    std::string id;
    bool dash = false;
    for (const char c : cpu) {
        const auto u = static_cast<unsigned char>(c);
        if (std::isalnum(u)) {
            if (dash && !id.empty()) id += '-';
            id += static_cast<char>(std::tolower(u));
            dash = false;
        } else {
            dash = true;
        }
    }
    if (id.empty()) id = "unknown";
    const std::uint64_t gib = (memory_bytes + (std::uint64_t{1} << 29)) >> 30;
    if (gib > 0) id += "-" + std::to_string(gib) + "g";
    return id;
}

Environment capture_environment() {
    Environment env;
    env.logical_cpus = logical_cpu_count();
    env.page_bytes = page_size();
#if defined(__aarch64__) || defined(__arm64__)
    env.arch = "arm64";
#elif defined(__x86_64__)
    env.arch = "x86_64";
#else
    env.arch = "unknown";
#endif
    fill_platform(env);
    env.machine_id = make_machine_id(env.cpu, env.memory_bytes);
    env.compiler = build_info::compiler;
    env.flags = build_info::flags;
    env.variant = build_info::variant;
    env.build_type = build_info::build_type;
    env.git = build_info::git_sha;
    env.dirty = build_info::git_dirty;
    env.timer_resolution_ns = timer_resolution_ns();
    env.timer_overhead_ns = timer_overhead_ns();
    env.timestamp = utc_timestamp();
    return env;
}

JsonObject to_json(const Environment& env) {
    JsonObject o;
    o.add("type", "env")
        .add("machine_id", env.machine_id)
        .add("cpu", env.cpu)
        .add("arch", env.arch)
        .add("logical_cpus", static_cast<std::uint64_t>(env.logical_cpus))
        .add("p_cores", static_cast<std::uint64_t>(env.p_cores))
        .add("e_cores", static_cast<std::uint64_t>(env.e_cores))
        .add("l1d_bytes", env.l1d_bytes)
        .add("l2_bytes", env.l2_bytes)
        .add("l3_bytes", env.l3_bytes)
        .add("line_bytes", env.line_bytes)
        .add("page_bytes", env.page_bytes)
        .add("memory_bytes", env.memory_bytes)
        .add("os", env.os)
        .add("kernel", env.kernel)
        .add("power", env.power)
        .add("compiler", env.compiler)
        .add("flags", env.flags)
        .add("variant", env.variant)
        .add("build_type", env.build_type)
        .add("git", env.git)
        .add("dirty", env.dirty)
        .add("counters", env.counters)
        .add("qos", env.qos)
        .add("timer_resolution_ns", env.timer_resolution_ns)
        .add("timer_overhead_ns", env.timer_overhead_ns)
        .add("timestamp", env.timestamp);
    return o;
}

}  // namespace cachelab
