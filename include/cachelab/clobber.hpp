#pragma once

#include <type_traits>

namespace cachelab {

// Forces `value` to be materialized, so the compiler cannot delete the work that produced it.
template <class T>
inline __attribute__((always_inline)) void do_not_optimize(T& value) {
    if constexpr (std::is_integral_v<T> || std::is_pointer_v<T>) {
        asm volatile("" : "+r"(value) : : "memory");
    } else {
        asm volatile("" : "+m"(value) : : "memory");
    }
}

template <class T>
inline __attribute__((always_inline)) void do_not_optimize(const T& value) {
    asm volatile("" : : "m"(value) : "memory");
}

// Tells the compiler every memory location may have been read or written.
inline __attribute__((always_inline)) void clobber_memory() { asm volatile("" : : : "memory"); }

}  // namespace cachelab
