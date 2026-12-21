#include "cachelab/placement.hpp"

#include <thread>

#if defined(__APPLE__)
#include <pthread.h>
#include <pthread/qos.h>
#elif defined(__linux__)
#include <pthread.h>
#include <sched.h>
#endif

namespace cachelab {

std::string_view to_string(Qos qos) noexcept {
    switch (qos) {
        case Qos::interactive: return "interactive";
        case Qos::background: return "background";
        case Qos::none: return "none";
    }
    return "unknown";
}

std::optional<Qos> parse_qos(std::string_view name) noexcept {
    for (const auto q : {Qos::interactive, Qos::background, Qos::none}) {
        if (to_string(q) == name) return q;
    }
    return std::nullopt;
}

bool apply_qos([[maybe_unused]] Qos qos) noexcept {
#if defined(__APPLE__)
    if (qos == Qos::none) return true;
    const qos_class_t cls = qos == Qos::interactive ? QOS_CLASS_USER_INTERACTIVE : QOS_CLASS_BACKGROUND;
    return pthread_set_qos_class_self_np(cls, 0) == 0;
#else
    return qos == Qos::none;
#endif
}

bool pin_current_thread([[maybe_unused]] unsigned cpu) noexcept {
#if defined(__linux__)
    if (cpu >= CPU_SETSIZE) return false;
    cpu_set_t set;
    CPU_ZERO(&set);
    CPU_SET(cpu, &set);
    return pthread_setaffinity_np(pthread_self(), sizeof set, &set) == 0;
#else
    return false;
#endif
}

unsigned logical_cpu_count() noexcept {
    const unsigned n = std::thread::hardware_concurrency();
    return n == 0 ? 1 : n;
}

}  // namespace cachelab
