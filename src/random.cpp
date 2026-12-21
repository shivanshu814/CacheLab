#include "cachelab/random.hpp"

#include <stdexcept>

namespace cachelab {

std::vector<std::uint32_t> sattolo_cycle(std::size_t n, std::uint64_t seed) {
    if (n == 0 || n > (std::size_t{1} << 32)) throw std::invalid_argument("sattolo_cycle needs 1 <= n <= 2^32");
    std::vector<std::uint32_t> order(n);
    for (std::size_t i = 0; i < n; ++i) order[i] = static_cast<std::uint32_t>(i);

    // Sattolo: like Fisher-Yates but j < i strictly, which yields a single n-cycle.
    Rng rng(seed);
    for (std::size_t i = n - 1; i > 0; --i) {
        const auto j = static_cast<std::size_t>(rng.below(i));
        std::swap(order[i], order[j]);
    }

    std::vector<std::uint32_t> next(n);
    for (std::size_t i = 0; i < n; ++i) next[order[i]] = order[(i + 1) % n];
    return next;
}

}  // namespace cachelab
