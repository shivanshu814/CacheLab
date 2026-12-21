#include "cachelab/memory.hpp"

#include <unistd.h>

#if defined(__linux__)
#include <sys/mman.h>
#elif defined(__APPLE__)
#include <sys/sysctl.h>
#endif

namespace cachelab {

std::size_t page_size() noexcept {
    static const std::size_t size = [] {
        const long v = sysconf(_SC_PAGESIZE);
        return v > 0 ? static_cast<std::size_t>(v) : std::size_t{4096};
    }();
    return size;
}

std::size_t cache_line_size() noexcept {
    static const std::size_t size = [] {
        long v = 0;
#if defined(__APPLE__)
        std::size_t len = sizeof v;
        if (sysctlbyname("hw.cachelinesize", &v, &len, nullptr, 0) != 0) v = 0;
#elif defined(_SC_LEVEL1_DCACHE_LINESIZE)
        v = sysconf(_SC_LEVEL1_DCACHE_LINESIZE);
#endif
        return v > 0 ? static_cast<std::size_t>(v) : std::size_t{64};
    }();
    return size;
}

void advise_huge_pages([[maybe_unused]] void* data, [[maybe_unused]] std::size_t bytes) noexcept {
#if defined(__linux__) && defined(MADV_HUGEPAGE)
    (void)madvise(data, bytes, MADV_HUGEPAGE);
#endif
}

void touch_pages(void* data, std::size_t bytes) noexcept {
    auto* p = static_cast<volatile unsigned char*>(data);
    const std::size_t step = page_size();
    for (std::size_t off = 0; off < bytes; off += step) p[off] = p[off];
    if (bytes > 0) p[bytes - 1] = p[bytes - 1];
}

}  // namespace cachelab
