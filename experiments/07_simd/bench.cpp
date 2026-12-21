// 07 SIMD: the same kernels written as a scalar loop, left to the auto-vectorizer, and written
// with intrinsics, at sizes from L1 to DRAM.
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>

#include "cachelab/bench.hpp"
#include "cachelab/memory.hpp"

#if defined(__aarch64__)
#include <arm_neon.h>
#define CACHELAB_SIMD_NAME "neon"
#elif defined(__x86_64__)
#include <immintrin.h>
#define CACHELAB_SIMD_NAME "avx2"
#define CACHELAB_AVX2 __attribute__((target("avx2,fma")))
#endif

#if defined(__clang__)
#define CACHELAB_NOVEC _Pragma("clang loop vectorize(disable) interleave(disable)")
#else
#define CACHELAB_NOVEC _Pragma("GCC novector")
#endif

using namespace cachelab;

namespace {

constexpr float kA = 2.0f;
constexpr float kNeedle = 500.0f;

// Small integers keep every partial sum exact in float in any order, so all implementations must
// agree bit for bit, with or without -ffast-math. The last x is the only one above kNeedle.
struct Arrays {
    std::size_t n;
    AlignedBuffer<float> x, y, out;
    float expect_sum = 0, expect_dot = 0;
    float got = 0;
    std::size_t got_index = 0;
    std::uint64_t passes = 0;

    explicit Arrays(std::size_t count) : n(count), x(count, 64), y(count, 64), out(count, 64) {
        double sum = 0, dot = 0;
        for (std::size_t i = 0; i < n; ++i) {
            x[i] = static_cast<float>(i % 4) - 1.0f;
            y[i] = static_cast<float>(i % 3) - 1.0f;
        }
        x[n - 1] = 1000.0f;
        for (std::size_t i = 0; i < n; ++i) {
            sum += x[i];
            dot += static_cast<double>(x[i]) * y[i];
        }
        expect_sum = static_cast<float>(sum);
        expect_dot = static_cast<float>(dot);
        if (expect_sum != sum || expect_dot != dot) throw std::logic_error("reference sums are not exact in float");
    }
};

namespace scalar {

float sum(const float* x, std::size_t n) {
    float s = 0;
    CACHELAB_NOVEC
    for (std::size_t i = 0; i < n; ++i) s += x[i];
    return s;
}

float dot(const float* x, const float* y, std::size_t n) {
    float s = 0;
    CACHELAB_NOVEC
    for (std::size_t i = 0; i < n; ++i) s += x[i] * y[i];
    return s;
}

void saxpy(const float* x, const float* y, float* out, std::size_t n) {
    CACHELAB_NOVEC
    for (std::size_t i = 0; i < n; ++i) out[i] = kA * x[i] + y[i];
}

void add(const float* x, const float* y, float* out, std::size_t n) {
    CACHELAB_NOVEC
    for (std::size_t i = 0; i < n; ++i) out[i] = x[i] + y[i];
}

std::size_t find(const float* x, std::size_t n) {
    CACHELAB_NOVEC
    for (std::size_t i = 0; i < n; ++i) {
        if (x[i] > kNeedle) return i;
    }
    return n;
}

}  // namespace scalar

// Plain loops: whatever the compiler does with them under the current flags. A float reduction
// is only vectorized when reassociation is allowed (-ffast-math), and the early-exit find only
// by compilers that vectorize early breaks.
namespace autovec {

float sum(const float* x, std::size_t n) {
    float s = 0;
    for (std::size_t i = 0; i < n; ++i) s += x[i];
    return s;
}

float dot(const float* x, const float* y, std::size_t n) {
    float s = 0;
    for (std::size_t i = 0; i < n; ++i) s += x[i] * y[i];
    return s;
}

void saxpy(const float* __restrict x, const float* __restrict y, float* __restrict out, std::size_t n) {
    for (std::size_t i = 0; i < n; ++i) out[i] = kA * x[i] + y[i];
}

void add(const float* __restrict x, const float* __restrict y, float* __restrict out, std::size_t n) {
    for (std::size_t i = 0; i < n; ++i) out[i] = x[i] + y[i];
}

std::size_t find(const float* x, std::size_t n) {
    for (std::size_t i = 0; i < n; ++i) {
        if (x[i] > kNeedle) return i;
    }
    return n;
}

}  // namespace autovec

// Hand-written vectors, 16 floats per iteration with four independent accumulators so the adds
// are throughput-bound rather than latency-bound.
namespace simd {

#if defined(__aarch64__)

float sum(const float* x, std::size_t n) {
    float32x4_t a0 = vdupq_n_f32(0), a1 = a0, a2 = a0, a3 = a0;
    std::size_t i = 0;
    for (; i + 16 <= n; i += 16) {
        a0 = vaddq_f32(a0, vld1q_f32(x + i));
        a1 = vaddq_f32(a1, vld1q_f32(x + i + 4));
        a2 = vaddq_f32(a2, vld1q_f32(x + i + 8));
        a3 = vaddq_f32(a3, vld1q_f32(x + i + 12));
    }
    float s = vaddvq_f32(vaddq_f32(vaddq_f32(a0, a1), vaddq_f32(a2, a3)));
    for (; i < n; ++i) s += x[i];
    return s;
}

float dot(const float* x, const float* y, std::size_t n) {
    float32x4_t a0 = vdupq_n_f32(0), a1 = a0, a2 = a0, a3 = a0;
    std::size_t i = 0;
    for (; i + 16 <= n; i += 16) {
        a0 = vfmaq_f32(a0, vld1q_f32(x + i), vld1q_f32(y + i));
        a1 = vfmaq_f32(a1, vld1q_f32(x + i + 4), vld1q_f32(y + i + 4));
        a2 = vfmaq_f32(a2, vld1q_f32(x + i + 8), vld1q_f32(y + i + 8));
        a3 = vfmaq_f32(a3, vld1q_f32(x + i + 12), vld1q_f32(y + i + 12));
    }
    float s = vaddvq_f32(vaddq_f32(vaddq_f32(a0, a1), vaddq_f32(a2, a3)));
    for (; i < n; ++i) s += x[i] * y[i];
    return s;
}

void saxpy(const float* x, const float* y, float* out, std::size_t n) {
    const float32x4_t a = vdupq_n_f32(kA);
    std::size_t i = 0;
    for (; i + 4 <= n; i += 4) vst1q_f32(out + i, vfmaq_f32(vld1q_f32(y + i), vld1q_f32(x + i), a));
    for (; i < n; ++i) out[i] = kA * x[i] + y[i];
}

void add(const float* x, const float* y, float* out, std::size_t n) {
    std::size_t i = 0;
    for (; i + 4 <= n; i += 4) vst1q_f32(out + i, vaddq_f32(vld1q_f32(x + i), vld1q_f32(y + i)));
    for (; i < n; ++i) out[i] = x[i] + y[i];
}

// From the original prototype: non-temporal pair stores (STNP) hint that the destination will not
// be read soon, so the core need not fetch those lines before writing them.
void add_nt(const float* x, const float* y, float* out, std::size_t n) {
    std::size_t i = 0;
    for (; i + 16 <= n; i += 16) {
        const float32x4_t r0 = vaddq_f32(vld1q_f32(x + i), vld1q_f32(y + i));
        const float32x4_t r1 = vaddq_f32(vld1q_f32(x + i + 4), vld1q_f32(y + i + 4));
        const float32x4_t r2 = vaddq_f32(vld1q_f32(x + i + 8), vld1q_f32(y + i + 8));
        const float32x4_t r3 = vaddq_f32(vld1q_f32(x + i + 12), vld1q_f32(y + i + 12));
        asm volatile(
            "stnp %q0, %q1, [%4]\n\t"
            "stnp %q2, %q3, [%4, #32]"
            :
            : "w"(r0), "w"(r1), "w"(r2), "w"(r3), "r"(out + i)
            : "memory");
    }
    for (; i < n; ++i) out[i] = x[i] + y[i];
}

std::size_t find(const float* x, std::size_t n) {
    const float32x4_t needle = vdupq_n_f32(kNeedle);
    std::size_t i = 0;
    for (; i + 16 <= n; i += 16) {
        const uint32x4_t m = vorrq_u32(vorrq_u32(vcgtq_f32(vld1q_f32(x + i), needle), vcgtq_f32(vld1q_f32(x + i + 4), needle)),
                                       vorrq_u32(vcgtq_f32(vld1q_f32(x + i + 8), needle), vcgtq_f32(vld1q_f32(x + i + 12), needle)));
        if (vmaxvq_u32(m) != 0) break;
    }
    for (; i < n; ++i) {
        if (x[i] > kNeedle) return i;
    }
    return n;
}

bool available() { return true; }

#elif defined(__x86_64__)

CACHELAB_AVX2 float hsum(__m256 v) {
    const __m128 s = _mm_add_ps(_mm256_castps256_ps128(v), _mm256_extractf128_ps(v, 1));
    const __m128 t = _mm_add_ps(s, _mm_movehl_ps(s, s));
    return _mm_cvtss_f32(_mm_add_ss(t, _mm_shuffle_ps(t, t, 1)));
}

CACHELAB_AVX2 float sum(const float* x, std::size_t n) {
    __m256 a0 = _mm256_setzero_ps(), a1 = a0, a2 = a0, a3 = a0;
    std::size_t i = 0;
    for (; i + 32 <= n; i += 32) {
        a0 = _mm256_add_ps(a0, _mm256_loadu_ps(x + i));
        a1 = _mm256_add_ps(a1, _mm256_loadu_ps(x + i + 8));
        a2 = _mm256_add_ps(a2, _mm256_loadu_ps(x + i + 16));
        a3 = _mm256_add_ps(a3, _mm256_loadu_ps(x + i + 24));
    }
    float s = hsum(_mm256_add_ps(_mm256_add_ps(a0, a1), _mm256_add_ps(a2, a3)));
    for (; i < n; ++i) s += x[i];
    return s;
}

CACHELAB_AVX2 float dot(const float* x, const float* y, std::size_t n) {
    __m256 a0 = _mm256_setzero_ps(), a1 = a0, a2 = a0, a3 = a0;
    std::size_t i = 0;
    for (; i + 32 <= n; i += 32) {
        a0 = _mm256_fmadd_ps(_mm256_loadu_ps(x + i), _mm256_loadu_ps(y + i), a0);
        a1 = _mm256_fmadd_ps(_mm256_loadu_ps(x + i + 8), _mm256_loadu_ps(y + i + 8), a1);
        a2 = _mm256_fmadd_ps(_mm256_loadu_ps(x + i + 16), _mm256_loadu_ps(y + i + 16), a2);
        a3 = _mm256_fmadd_ps(_mm256_loadu_ps(x + i + 24), _mm256_loadu_ps(y + i + 24), a3);
    }
    float s = hsum(_mm256_add_ps(_mm256_add_ps(a0, a1), _mm256_add_ps(a2, a3)));
    for (; i < n; ++i) s += x[i] * y[i];
    return s;
}

CACHELAB_AVX2 void saxpy(const float* x, const float* y, float* out, std::size_t n) {
    const __m256 a = _mm256_set1_ps(kA);
    std::size_t i = 0;
    for (; i + 8 <= n; i += 8) _mm256_storeu_ps(out + i, _mm256_fmadd_ps(a, _mm256_loadu_ps(x + i), _mm256_loadu_ps(y + i)));
    for (; i < n; ++i) out[i] = kA * x[i] + y[i];
}

CACHELAB_AVX2 void add(const float* x, const float* y, float* out, std::size_t n) {
    std::size_t i = 0;
    for (; i + 8 <= n; i += 8) _mm256_storeu_ps(out + i, _mm256_add_ps(_mm256_loadu_ps(x + i), _mm256_loadu_ps(y + i)));
    for (; i < n; ++i) out[i] = x[i] + y[i];
}

// Streaming stores bypass the caches; `out` is 64-byte aligned, as _mm256_stream_ps requires.
CACHELAB_AVX2 void add_nt(const float* x, const float* y, float* out, std::size_t n) {
    std::size_t i = 0;
    for (; i + 8 <= n; i += 8) _mm256_stream_ps(out + i, _mm256_add_ps(_mm256_loadu_ps(x + i), _mm256_loadu_ps(y + i)));
    _mm_sfence();
    for (; i < n; ++i) out[i] = x[i] + y[i];
}

CACHELAB_AVX2 std::size_t find(const float* x, std::size_t n) {
    const __m256 needle = _mm256_set1_ps(kNeedle);
    std::size_t i = 0;
    for (; i + 32 <= n; i += 32) {
        const __m256 m = _mm256_or_ps(
            _mm256_or_ps(_mm256_cmp_ps(_mm256_loadu_ps(x + i), needle, _CMP_GT_OQ),
                         _mm256_cmp_ps(_mm256_loadu_ps(x + i + 8), needle, _CMP_GT_OQ)),
            _mm256_or_ps(_mm256_cmp_ps(_mm256_loadu_ps(x + i + 16), needle, _CMP_GT_OQ),
                         _mm256_cmp_ps(_mm256_loadu_ps(x + i + 24), needle, _CMP_GT_OQ)));
        if (_mm256_movemask_ps(m) != 0) break;
    }
    for (; i < n; ++i) {
        if (x[i] > kNeedle) return i;
    }
    return n;
}

bool available() {
    __builtin_cpu_init();
    return __builtin_cpu_supports("avx2") && __builtin_cpu_supports("fma");
}

#else

bool available() { return false; }

#endif

}  // namespace simd

using Reduce = float (*)(const float*, std::size_t);
using Dot = float (*)(const float*, const float*, std::size_t);
using Map = void (*)(const float*, const float*, float*, std::size_t);
using Find = std::size_t (*)(const float*, std::size_t);

// One op is one element; n is a multiple of the array length, so runs are whole passes.
template <class F>
void passes(State& s, std::uint64_t n, F&& pass) {
    auto& a = s.fixture<Arrays>();
    const std::uint64_t count = n / a.n;
    for (std::uint64_t p = 0; p < count; ++p) {
        pass(a);
        clobber_memory();
    }
    a.passes += count;
}

Case& kernel(const std::string& name, double bytes_per_element) {
    return Registry::add(CACHELAB_EXPERIMENT_NAME, name)
        .sweep("n", {2048, 65536, 8'388'608})
        .counters({CounterGroup::core})
        .ops_granularity([](const State& s) { return static_cast<std::uint64_t>(s.param("n")); })
        .bytes_per_op([bytes_per_element](const State&) { return bytes_per_element; })
        .setup([](State& s) { s.emplace_fixture<Arrays>(s.size_param("n")); });
}

void register_impl(const std::string& impl, Reduce sum, Dot dot, Map saxpy, Map add, Find find) {
    kernel("sum/" + impl, 4)
        .run([sum](State& s, std::uint64_t n) {
            passes(s, n, [sum](Arrays& a) {
                a.got = sum(a.x.data(), a.n);
                do_not_optimize(a.got);
            });
        })
        .validate([](State& s) {
            const auto& a = s.fixture<Arrays>();
            return a.passes > 0 && a.got == a.expect_sum;
        });

    kernel("dot/" + impl, 8)
        .run([dot](State& s, std::uint64_t n) {
            passes(s, n, [dot](Arrays& a) {
                a.got = dot(a.x.data(), a.y.data(), a.n);
                do_not_optimize(a.got);
            });
        })
        .validate([](State& s) {
            const auto& a = s.fixture<Arrays>();
            return a.passes > 0 && a.got == a.expect_dot;
        });

    const auto map_case = [](const std::string& name, Map f, float scale) {
        kernel(name, 12)
            .run([f](State& s, std::uint64_t n) {
                passes(s, n, [f](Arrays& a) { f(a.x.data(), a.y.data(), a.out.data(), a.n); });
            })
            .validate([scale](State& s) {
                const auto& a = s.fixture<Arrays>();
                for (std::size_t i = 0; i < a.n; ++i) {
                    if (a.out[i] != scale * a.x[i] + a.y[i]) return false;
                }
                return a.passes > 0;
            });
    };
    map_case("saxpy/" + impl, saxpy, kA);
    map_case("add/" + impl, add, 1.0f);

    kernel("find/" + impl, 4)
        .run([find](State& s, std::uint64_t n) {
            passes(s, n, [find](Arrays& a) {
                a.got_index = find(a.x.data(), a.n);
                do_not_optimize(a.got_index);
            });
        })
        .validate([](State& s) {
            const auto& a = s.fixture<Arrays>();
            return a.passes > 0 && a.got_index == a.n - 1;
        });
}

[[maybe_unused]] const bool registered = [] {
    register_impl("scalar", scalar::sum, scalar::dot, scalar::saxpy, scalar::add, scalar::find);
    register_impl("auto", autovec::sum, autovec::dot, autovec::saxpy, autovec::add, autovec::find);
#if defined(__aarch64__) || defined(__x86_64__)
    if (simd::available()) {
        register_impl(CACHELAB_SIMD_NAME, simd::sum, simd::dot, simd::saxpy, simd::add, simd::find);
        kernel(std::string("add/") + CACHELAB_SIMD_NAME + "-nt", 12)
            .run([](State& s, std::uint64_t n) {
                passes(s, n, [](Arrays& a) { simd::add_nt(a.x.data(), a.y.data(), a.out.data(), a.n); });
            })
            .validate([](State& s) {
                const auto& a = s.fixture<Arrays>();
                for (std::size_t i = 0; i < a.n; ++i) {
                    if (a.out[i] != a.x[i] + a.y[i]) return false;
                }
                return a.passes > 0;
            });
    }
#endif
    return true;
}();

}  // namespace
