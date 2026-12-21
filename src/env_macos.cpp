#include <sys/sysctl.h>

#include <array>
#include <cstdio>
#include <cstring>
#include <string>

#include "cachelab/env.hpp"

namespace cachelab {

namespace {

std::string sysctl_string(const char* name) {
    std::size_t len = 0;
    if (sysctlbyname(name, nullptr, &len, nullptr, 0) != 0 || len == 0) return {};
    std::string out(len, '\0');
    if (sysctlbyname(name, out.data(), &len, nullptr, 0) != 0) return {};
    out.resize(len > 0 && out[len - 1] == '\0' ? len - 1 : len);
    return out;
}

std::uint64_t sysctl_u64(const char* name) {
    std::uint64_t v64 = 0;
    std::size_t len = sizeof v64;
    if (sysctlbyname(name, &v64, &len, nullptr, 0) != 0) return 0;
    if (len == sizeof(std::uint32_t)) {
        std::uint32_t v32 = 0;
        std::memcpy(&v32, &v64, sizeof v32);
        return v32;
    }
    return v64;
}

// Power source and Low Power Mode from pmset; "unknown" if it cannot be read.
std::string power_state() {
    std::string out;
    if (FILE* p = popen("/usr/bin/pmset -g batt 2>/dev/null; /usr/bin/pmset -g 2>/dev/null", "r")) {
        std::array<char, 256> buf{};
        while (std::fgets(buf.data(), static_cast<int>(buf.size()), p)) out += buf.data();
        pclose(p);
    }
    std::string state = "unknown";
    if (out.find("'AC Power'") != std::string::npos) state = "ac";
    if (out.find("'Battery Power'") != std::string::npos) state = "battery";
    const auto lpm = out.find("lowpowermode");
    if (lpm != std::string::npos && out.find('1', lpm) < out.find('\n', lpm)) state += ",low-power-mode";
    return state;
}

}  // namespace

void fill_platform(Environment& env) {
    env.cpu = sysctl_string("machdep.cpu.brand_string");
    const std::uint64_t levels = sysctl_u64("hw.nperflevels");
    env.p_cores = static_cast<unsigned>(levels > 0 ? sysctl_u64("hw.perflevel0.physicalcpu") : sysctl_u64("hw.physicalcpu"));
    env.e_cores = static_cast<unsigned>(levels > 1 ? sysctl_u64("hw.perflevel1.physicalcpu") : 0);
    env.l1d_bytes = levels > 0 ? sysctl_u64("hw.perflevel0.l1dcachesize") : sysctl_u64("hw.l1dcachesize");
    env.l2_bytes = levels > 0 ? sysctl_u64("hw.perflevel0.l2cachesize") : sysctl_u64("hw.l2cachesize");
    env.l3_bytes = sysctl_u64("hw.l3cachesize");
    env.line_bytes = sysctl_u64("hw.cachelinesize");
    env.memory_bytes = sysctl_u64("hw.memsize");
    env.os = "macOS " + sysctl_string("kern.osproductversion");
    env.kernel = sysctl_string("kern.osrelease");
    env.power = power_state();
}

}  // namespace cachelab
