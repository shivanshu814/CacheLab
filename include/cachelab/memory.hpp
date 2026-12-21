#pragma once

#include <cstddef>
#include <cstdlib>
#include <new>
#include <span>
#include <stdexcept>
#include <type_traits>
#include <utility>

namespace cachelab {

std::size_t page_size() noexcept;

// L1 data cache line size reported by the OS: 128 on Apple Silicon, 64 on most x86-64.
std::size_t cache_line_size() noexcept;

// Asks the kernel for transparent huge pages where supported (Linux); no-op elsewhere.
void advise_huge_pages(void* data, std::size_t bytes) noexcept;

// Writes one byte per page so page faults happen now rather than inside a timed region.
void touch_pages(void* data, std::size_t bytes) noexcept;

// Heap array with chosen alignment. Elements are value-initialized and every page is touched.
template <class T>
class AlignedBuffer {
    static_assert(std::is_trivially_destructible_v<T>, "AlignedBuffer holds trivial types only");

public:
    AlignedBuffer() = default;

    explicit AlignedBuffer(std::size_t count, std::size_t alignment = 0) : size_(count) {
        if (alignment == 0) alignment = page_size();
        if (alignment < alignof(T) || (alignment & (alignment - 1)) != 0 || alignment % sizeof(void*) != 0) {
            throw std::invalid_argument("alignment must be a power of two, at least alignof(T) and sizeof(void*)");
        }
        bytes_ = count * sizeof(T);
        if (bytes_ == 0) return;
        void* p = nullptr;
        if (posix_memalign(&p, alignment, bytes_) != 0) throw std::bad_alloc();
        data_ = static_cast<T*>(p);
        for (std::size_t i = 0; i < count; ++i) ::new (static_cast<void*>(data_ + i)) T();
        touch_pages(data_, bytes_);
    }

    AlignedBuffer(AlignedBuffer&& other) noexcept
        : data_(std::exchange(other.data_, nullptr)),
          size_(std::exchange(other.size_, 0)),
          bytes_(std::exchange(other.bytes_, 0)) {}

    AlignedBuffer& operator=(AlignedBuffer&& other) noexcept {
        if (this != &other) {
            std::free(data_);
            data_ = std::exchange(other.data_, nullptr);
            size_ = std::exchange(other.size_, 0);
            bytes_ = std::exchange(other.bytes_, 0);
        }
        return *this;
    }

    AlignedBuffer(const AlignedBuffer&) = delete;
    AlignedBuffer& operator=(const AlignedBuffer&) = delete;
    ~AlignedBuffer() { std::free(data_); }

    T* data() noexcept { return data_; }
    const T* data() const noexcept { return data_; }
    std::size_t size() const noexcept { return size_; }
    std::size_t bytes() const noexcept { return bytes_; }
    T& operator[](std::size_t i) noexcept { return data_[i]; }
    const T& operator[](std::size_t i) const noexcept { return data_[i]; }
    std::span<T> span() noexcept { return {data_, size_}; }
    std::span<const T> span() const noexcept { return {data_, size_}; }

private:
    T* data_ = nullptr;
    std::size_t size_ = 0;
    std::size_t bytes_ = 0;
};

}  // namespace cachelab
