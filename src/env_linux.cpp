#include <sys/utsname.h>
#include <unistd.h>

#include <cctype>
#include <filesystem>
#include <fstream>
#include <set>
#include <string>

#include "cachelab/env.hpp"

namespace cachelab {

namespace {

std::string read_first_line(const std::filesystem::path& path) {
    std::ifstream in(path);
    std::string line;
    std::getline(in, line);
    return line;
}

// "48K", "1280K", "32M" as in sysfs cache sizes.
std::uint64_t parse_size(const std::string& s) {
    std::uint64_t v = 0;
    std::size_t i = 0;
    while (i < s.size() && s[i] >= '0' && s[i] <= '9') v = v * 10 + static_cast<std::uint64_t>(s[i++] - '0');
    if (i < s.size() && (s[i] == 'K' || s[i] == 'k')) v <<= 10;
    if (i < s.size() && (s[i] == 'M' || s[i] == 'm')) v <<= 20;
    return v;
}

std::string cpuinfo_value(const std::string& key) {
    std::ifstream in("/proc/cpuinfo");
    std::string line;
    while (std::getline(in, line)) {
        if (line.rfind(key, 0) == 0) {
            const auto colon = line.find(':');
            if (colon != std::string::npos) {
                const auto start = line.find_first_not_of(" \t", colon + 1);
                return start == std::string::npos ? "" : line.substr(start);
            }
        }
    }
    return {};
}

}  // namespace

void fill_platform(Environment& env) {
    namespace fs = std::filesystem;
    env.cpu = cpuinfo_value("model name");
    if (env.cpu.empty()) env.cpu = "unknown";

    std::error_code ec;
    for (const auto& entry : fs::directory_iterator("/sys/devices/system/cpu/cpu0/cache", ec)) {
        if (entry.path().filename().string().rfind("index", 0) != 0) continue;
        const std::string level = read_first_line(entry.path() / "level");
        const std::string type = read_first_line(entry.path() / "type");
        const std::uint64_t size = parse_size(read_first_line(entry.path() / "size"));
        if (level == "1" && type == "Data") {
            env.l1d_bytes = size;
            env.line_bytes = parse_size(read_first_line(entry.path() / "coherency_line_size"));
        } else if (level == "2") {
            env.l2_bytes = size;
        } else if (level == "3") {
            env.l3_bytes = size;
        }
    }

    std::set<std::string> cores;
    for (const auto& entry : fs::directory_iterator("/sys/devices/system/cpu", ec)) {
        const std::string name = entry.path().filename().string();
        if (name.size() > 3 && name.rfind("cpu", 0) == 0 && std::isdigit(static_cast<unsigned char>(name[3]))) {
            const std::string siblings = read_first_line(entry.path() / "topology" / "thread_siblings_list");
            if (!siblings.empty()) cores.insert(siblings);
        }
    }
    env.p_cores = cores.empty() ? env.logical_cpus : static_cast<unsigned>(cores.size());

    const long pages = sysconf(_SC_PHYS_PAGES);
    if (pages > 0) env.memory_bytes = static_cast<std::uint64_t>(pages) * env.page_bytes;

    std::ifstream release("/etc/os-release");
    std::string line;
    while (std::getline(release, line)) {
        if (line.rfind("PRETTY_NAME=", 0) == 0) {
            env.os = line.substr(12);
            if (env.os.size() >= 2 && env.os.front() == '"') env.os = env.os.substr(1, env.os.size() - 2);
        }
    }
    if (env.os.empty()) env.os = "Linux";
    utsname u{};
    if (uname(&u) == 0) env.kernel = u.release;
    const std::string governor = read_first_line("/sys/devices/system/cpu/cpu0/cpufreq/scaling_governor");
    env.power = governor.empty() ? "unknown" : "governor:" + governor;
}

}  // namespace cachelab
