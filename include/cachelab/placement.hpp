#pragma once

#include <optional>
#include <string_view>

namespace cachelab {

// macOS cannot pin threads; quality of service only steers them toward P-cores or E-cores.
enum class Qos { interactive, background, none };

std::string_view to_string(Qos qos) noexcept;
std::optional<Qos> parse_qos(std::string_view name) noexcept;

// Applies the QoS class to the calling thread. Returns false where unsupported (Linux).
bool apply_qos(Qos qos) noexcept;

// Pins the calling thread to one logical CPU. Returns false where unsupported (macOS) or on error.
bool pin_current_thread(unsigned cpu) noexcept;

unsigned logical_cpu_count() noexcept;

}  // namespace cachelab
