// 05 AoS vs SoA: the same particle update over three memory layouts, touching a growing number of
// fields, so the cost of loading fields that are not used becomes visible.
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>

#include "cachelab/bench.hpp"
#include "cachelab/memory.hpp"

using namespace cachelab;

namespace {

constexpr int kFields = 16;  // 16 floats: one 64-byte particle
constexpr int kLanes = 8;    // particles per AoSoA block
// dt is a power of two and inputs are multiples of 1/1024, so every v * dt is exact and fused or
// separate multiply-adds round alike: the self-check stays bit-exact under -ffast-math.
constexpr float kDt = 1.0f / 1024;

float initial(std::size_t i, int field) noexcept {
    return static_cast<float>((i * kFields + static_cast<std::size_t>(field)) % 1024) / 1024;
}

// The update touching F fields: F == 1 bumps field 0, otherwise each of the first F/2 fields
// advances by the field 8 places later times dt, like position += velocity * dt.
struct Particle {
    float f[kFields];
};
static_assert(sizeof(Particle) == 64);

struct Block {
    float f[kFields][kLanes];
};

struct Layouts {
    std::size_t count;
    std::size_t cursor = 0;
    std::uint64_t total = 0;

    explicit Layouts(std::size_t n) : count(n) {}
    virtual ~Layouts() = default;
    virtual void run(int fields, std::size_t begin, std::size_t end) = 0;
    virtual float get(std::size_t i, int field) const = 0;
};

struct Aos final : Layouts {
    AlignedBuffer<Particle> p;

    explicit Aos(std::size_t n) : Layouts(n), p(n) {
        for (std::size_t i = 0; i < n; ++i) {
            for (int j = 0; j < kFields; ++j) p[i].f[j] = initial(i, j);
        }
    }

    template <int F>
    void run_fields(std::size_t begin, std::size_t end) {
        Particle* ps = p.data();
        for (std::size_t i = begin; i < end; ++i) {
            if constexpr (F == 1) {
                ps[i].f[0] += kDt;
            } else {
                for (int j = 0; j < F / 2; ++j) ps[i].f[j] += ps[i].f[8 + j] * kDt;
            }
        }
    }

    void run(int fields, std::size_t b, std::size_t e) override {
        switch (fields) {
            case 1: run_fields<1>(b, e); break;
            case 2: run_fields<2>(b, e); break;
            case 4: run_fields<4>(b, e); break;
            case 8: run_fields<8>(b, e); break;
            default: run_fields<16>(b, e); break;
        }
    }

    float get(std::size_t i, int field) const override { return p[i].f[field]; }
};

struct Soa final : Layouts {
    std::array<AlignedBuffer<float>, kFields> arrays;

    explicit Soa(std::size_t n) : Layouts(n) {
        for (int j = 0; j < kFields; ++j) {
            arrays[static_cast<std::size_t>(j)] = AlignedBuffer<float>(n);
            for (std::size_t i = 0; i < n; ++i) arrays[static_cast<std::size_t>(j)][i] = initial(i, j);
        }
    }

    // Field pair by field pair with restrict pointers: each inner loop streams two arrays and
    // vectorizes. Every particle still gets exactly one update per op.
    template <int F>
    void run_fields(std::size_t begin, std::size_t end) {
        if constexpr (F == 1) {
            float* __restrict x = arrays[0].data();
            for (std::size_t i = begin; i < end; ++i) x[i] += kDt;
        } else {
            for (int j = 0; j < F / 2; ++j) {
                float* __restrict x = arrays[static_cast<std::size_t>(j)].data();
                const float* __restrict v = arrays[static_cast<std::size_t>(8 + j)].data();
                for (std::size_t i = begin; i < end; ++i) x[i] += v[i] * kDt;
            }
        }
    }

    void run(int fields, std::size_t b, std::size_t e) override {
        switch (fields) {
            case 1: run_fields<1>(b, e); break;
            case 2: run_fields<2>(b, e); break;
            case 4: run_fields<4>(b, e); break;
            case 8: run_fields<8>(b, e); break;
            default: run_fields<16>(b, e); break;
        }
    }

    float get(std::size_t i, int field) const override { return arrays[static_cast<std::size_t>(field)][i]; }
};

struct Aosoa final : Layouts {
    AlignedBuffer<Block> blocks;

    explicit Aosoa(std::size_t n) : Layouts(n), blocks((n + kLanes - 1) / kLanes) {
        for (std::size_t i = 0; i < n; ++i) {
            for (int j = 0; j < kFields; ++j) at(i, j) = initial(i, j);
        }
    }

    float& at(std::size_t i, int field) noexcept { return blocks[i / kLanes].f[field][i % kLanes]; }
    float at(std::size_t i, int field) const noexcept { return blocks[i / kLanes].f[field][i % kLanes]; }

    template <int F>
    void one(std::size_t i) noexcept {
        if constexpr (F == 1) {
            at(i, 0) += kDt;
        } else {
            for (int j = 0; j < F / 2; ++j) at(i, j) += at(i, 8 + j) * kDt;
        }
    }

    template <int F>
    void run_fields(std::size_t begin, std::size_t end) {
        std::size_t i = begin;
        for (; i < end && i % kLanes != 0; ++i) one<F>(i);
        for (; i + kLanes <= end; i += kLanes) {
            Block& b = blocks[i / kLanes];
            if constexpr (F == 1) {
                for (int l = 0; l < kLanes; ++l) b.f[0][l] += kDt;
            } else {
                for (int j = 0; j < F / 2; ++j) {
                    for (int l = 0; l < kLanes; ++l) b.f[j][l] += b.f[8 + j][l] * kDt;
                }
            }
        }
        for (; i < end; ++i) one<F>(i);
    }

    void run(int fields, std::size_t b, std::size_t e) override {
        switch (fields) {
            case 1: run_fields<1>(b, e); break;
            case 2: run_fields<2>(b, e); break;
            case 4: run_fields<4>(b, e); break;
            case 8: run_fields<8>(b, e); break;
            default: run_fields<16>(b, e); break;
        }
    }

    float get(std::size_t i, int field) const override { return at(i, field); }
};

// One op is one particle updated; ops walk the particles cyclically, so after `total` ops particle
// i has been updated total / count times, plus one if i < total % count.
void run_ops(State& s, std::uint64_t n) {
    auto& l = *s.fixture<std::unique_ptr<Layouts>>();
    const int fields = static_cast<int>(s.param("fields"));
    for (std::uint64_t left = n; left > 0;) {
        const std::size_t room = l.count - l.cursor;
        const std::size_t take = left < room ? static_cast<std::size_t>(left) : room;
        l.run(fields, l.cursor, l.cursor + take);
        l.cursor = (l.cursor + take) % l.count;
        left -= take;
    }
    clobber_memory();
    l.total += n;
}

// Replays the expected updates for a few particles one at a time and compares bit for bit.
bool validate(State& s) {
    const auto& l = *s.fixture<std::unique_ptr<Layouts>>();
    const int fields = static_cast<int>(s.param("fields"));
    for (const std::size_t i : {std::size_t{0}, l.count / 2, l.count - 1}) {
        const std::uint64_t times = l.total / l.count + (i < l.total % l.count ? 1 : 0);
        float f[kFields];
        for (int j = 0; j < kFields; ++j) f[j] = initial(i, j);
        for (std::uint64_t t = 0; t < times; ++t) {
            if (fields == 1) {
                f[0] += kDt;
            } else {
                for (int j = 0; j < fields / 2; ++j) f[j] += f[8 + j] * kDt;
            }
        }
        for (int j = 0; j < kFields; ++j) {
            if (l.get(i, j) != f[j]) return false;
        }
    }
    return true;
}

template <class L>
void register_layout(const char* name) {
    Registry::add(CACHELAB_EXPERIMENT_NAME, name)
        .sweep("count", {2048, 32768, 2'097'152})
        .sweep("fields", {1, 2, 4, 8, 16})
        .counters({CounterGroup::core, CounterGroup::l1d})
        .setup([](State& s) { s.emplace_fixture<std::unique_ptr<Layouts>>(std::make_unique<L>(s.size_param("count"))); })
        .run(run_ops)
        .validate(validate);
}

[[maybe_unused]] const bool registered = [] {
    register_layout<Aos>("aos");
    register_layout<Soa>("soa");
    register_layout<Aosoa>("aosoa-8");
    return true;
}();

}  // namespace
