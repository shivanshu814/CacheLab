#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <typeinfo>
#include <utility>
#include <vector>

#include "cachelab/clobber.hpp"
#include "cachelab/counters.hpp"

namespace cachelab {

constexpr std::int64_t operator""_KiB(unsigned long long v) { return static_cast<std::int64_t>(v) << 10; }
constexpr std::int64_t operator""_MiB(unsigned long long v) { return static_cast<std::int64_t>(v) << 20; }
constexpr std::int64_t operator""_GiB(unsigned long long v) { return static_cast<std::int64_t>(v) << 30; }

// Powers of two from lo to hi inclusive. Throws unless 0 < lo <= hi.
std::vector<std::int64_t> pow2_range(std::int64_t lo, std::int64_t hi);
// lo, lo+step, ... up to hi inclusive. Throws unless step > 0 and lo <= hi.
std::vector<std::int64_t> linear_range(std::int64_t lo, std::int64_t hi, std::int64_t step);

using Params = std::vector<std::pair<std::string, std::int64_t>>;

// Per sweep point: the parameters, and one fixture built by setup and used by run.
class State {
public:
    explicit State(Params params) : params_(std::move(params)) {}

    std::int64_t param(std::string_view name) const;
    // Same, as an unsigned size; throws if negative.
    std::size_t size_param(std::string_view name) const;
    const Params& params() const noexcept { return params_; }

    template <class T, class... Args>
    T& emplace_fixture(Args&&... args) {
        auto owned = std::make_unique<T>(std::forward<Args>(args)...);
        T& ref = *owned;
        fixture_ = std::unique_ptr<void, void (*)(void*)>(owned.release(), [](void* p) { delete static_cast<T*>(p); });
        fixture_type_ = &typeid(T);
        return ref;
    }

    template <class T>
    T& fixture() {
        if (!fixture_ || *fixture_type_ != typeid(T)) throw std::logic_error("fixture missing or of another type");
        return *static_cast<T*>(fixture_.get());
    }

    void reset_fixture() noexcept {
        fixture_.reset();
        fixture_type_ = nullptr;
    }

    // Free-form facts about this point, reported with the result (e.g. which ISA path ran).
    void note(std::string key, std::string value) { notes_.emplace_back(std::move(key), std::move(value)); }
    const std::vector<std::pair<std::string, std::string>>& notes() const noexcept { return notes_; }

private:
    Params params_;
    std::unique_ptr<void, void (*)(void*)> fixture_{nullptr, [](void*) {}};
    const std::type_info* fixture_type_ = nullptr;
    std::vector<std::pair<std::string, std::string>> notes_;
};

using SetupFn = std::function<void(State&)>;
using RunFn = std::function<void(State&, std::uint64_t n)>;
using ValidateFn = std::function<bool(State&)>;
using BytesFn = std::function<double(const State&)>;
using GranularityFn = std::function<std::uint64_t(const State&)>;

// One benchmark: run(state, n) performs n operations and is timed as a whole.
class Case {
public:
    Case(std::string experiment, std::string name) : experiment_(std::move(experiment)), name_(std::move(name)) {}

    Case& sweep(std::string param, std::vector<std::int64_t> values);
    Case& setup(SetupFn fn) { setup_ = std::move(fn); return *this; }
    Case& run(RunFn fn) { run_ = std::move(fn); return *this; }
    Case& teardown(SetupFn fn) { teardown_ = std::move(fn); return *this; }
    // Checks the work after the timed runs; a false result fails the run under --validate.
    Case& validate(ValidateFn fn) { validate_ = std::move(fn); return *this; }
    // Bytes moved per operation, to report bandwidth.
    Case& bytes_per_op(BytesFn fn) { bytes_ = std::move(fn); return *this; }
    // Counter groups this case is explained by, used when --counters is "auto".
    Case& counters(std::vector<CounterGroup> groups) { groups_ = std::move(groups); return *this; }
    // Upper bound on n for one sample, for cases whose memory grows with n.
    Case& max_ops(std::uint64_t n) { max_ops_ = n; return *this; }
    // Every n given to run is a multiple of this, for cases whose work comes in whole units such
    // as passes over an array, so the reported time per op divides by the ops really done.
    Case& ops_granularity(GranularityFn fn) { granularity_ = std::move(fn); return *this; }

    const std::string& experiment() const noexcept { return experiment_; }
    const std::string& name() const noexcept { return name_; }
    std::string full_name() const { return experiment_ + "/" + name_; }
    // Cartesian product of all sweeps, first sweep varying slowest. One empty point if none.
    std::vector<Params> points() const;

    const SetupFn& setup_fn() const noexcept { return setup_; }
    const RunFn& run_fn() const noexcept { return run_; }
    const SetupFn& teardown_fn() const noexcept { return teardown_; }
    const ValidateFn& validate_fn() const noexcept { return validate_; }
    const BytesFn& bytes_fn() const noexcept { return bytes_; }
    const std::vector<CounterGroup>& counter_groups() const noexcept { return groups_; }
    std::uint64_t max_ops() const noexcept { return max_ops_; }
    const GranularityFn& granularity_fn() const noexcept { return granularity_; }

private:
    std::string experiment_;
    std::string name_;
    std::vector<std::pair<std::string, std::vector<std::int64_t>>> sweeps_;
    SetupFn setup_;
    RunFn run_;
    SetupFn teardown_;
    ValidateFn validate_;
    BytesFn bytes_;
    std::vector<CounterGroup> groups_{CounterGroup::core};
    std::uint64_t max_ops_ = std::uint64_t{1} << 40;
    GranularityFn granularity_;
};

class Registry {
public:
    static Case& add(std::string experiment, std::string name);
    static const std::vector<std::unique_ptr<Case>>& cases();
};

}  // namespace cachelab

#ifndef CACHELAB_EXPERIMENT_NAME
#define CACHELAB_EXPERIMENT_NAME "unnamed"
#endif

#define CACHELAB_CONCAT_INNER(a, b) a##b
#define CACHELAB_CONCAT(a, b) CACHELAB_CONCAT_INNER(a, b)

// Registers a case at static-initialization time: CACHELAB_BENCH("name").sweep(...).run(...);
#define CACHELAB_BENCH(name)                                                             \
    [[maybe_unused]] static ::cachelab::Case& CACHELAB_CONCAT(cachelab_case_, __LINE__) = \
        ::cachelab::Registry::add(CACHELAB_EXPERIMENT_NAME, name)
