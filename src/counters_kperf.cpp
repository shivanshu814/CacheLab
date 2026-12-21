// Apple Silicon PMU access through the private kperf and kperfdata frameworks, loaded at run
// time. Event names come from the CPU's own database under /usr/share/kpep. Needs root.
#include <dlfcn.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <string>
#include <vector>

#include "cachelab/counters.hpp"

namespace cachelab {

namespace {

constexpr std::uint32_t kClassConfigurable = 1U << 1;
constexpr std::size_t kMaxCounters = 32;

using kpc_config_t = std::uint64_t;
struct kpep_db;
struct kpep_config;
struct kpep_event;

struct Api {
    int (*kpc_force_all_ctrs_set)(int);
    int (*kpc_force_all_ctrs_get)(int*);
    int (*kpc_set_config)(std::uint32_t, kpc_config_t*);
    int (*kpc_set_counting)(std::uint32_t);
    int (*kpc_set_thread_counting)(std::uint32_t);
    int (*kpc_get_thread_counters)(std::uint32_t, std::uint32_t, std::uint64_t*);
    int (*kpep_db_create)(const char*, kpep_db**);
    void (*kpep_db_free)(kpep_db*);
    int (*kpep_db_event)(kpep_db*, const char*, kpep_event**);
    int (*kpep_config_create)(kpep_db*, kpep_config**);
    void (*kpep_config_free)(kpep_config*);
    int (*kpep_config_add_event)(kpep_config*, kpep_event**, std::uint32_t, std::uint32_t*);
    int (*kpep_config_force_counters)(kpep_config*);
    int (*kpep_config_kpc)(kpep_config*, kpc_config_t*, std::size_t);
    int (*kpep_config_kpc_count)(kpep_config*, std::size_t*);
    int (*kpep_config_kpc_classes)(kpep_config*, std::uint32_t*);
    int (*kpep_config_kpc_map)(kpep_config*, std::size_t*, std::size_t);
};

template <class F>
bool bind(void* lib, const char* name, F& fn) {
    fn = reinterpret_cast<F>(dlsym(lib, name));
    return fn != nullptr;
}

bool load(Api& api, std::string& reason) {
    void* kperf = dlopen("/System/Library/PrivateFrameworks/kperf.framework/kperf", RTLD_LAZY);
    void* kperfdata = dlopen("/System/Library/PrivateFrameworks/kperfdata.framework/kperfdata", RTLD_LAZY);
    if (!kperf || !kperfdata) {
        reason = "cannot load the kperf frameworks";
        return false;
    }
    const bool ok = bind(kperf, "kpc_force_all_ctrs_set", api.kpc_force_all_ctrs_set) &&
                    bind(kperf, "kpc_force_all_ctrs_get", api.kpc_force_all_ctrs_get) &&
                    bind(kperf, "kpc_set_config", api.kpc_set_config) &&
                    bind(kperf, "kpc_set_counting", api.kpc_set_counting) &&
                    bind(kperf, "kpc_set_thread_counting", api.kpc_set_thread_counting) &&
                    bind(kperf, "kpc_get_thread_counters", api.kpc_get_thread_counters) &&
                    bind(kperfdata, "kpep_db_create", api.kpep_db_create) &&
                    bind(kperfdata, "kpep_db_free", api.kpep_db_free) &&
                    bind(kperfdata, "kpep_db_event", api.kpep_db_event) &&
                    bind(kperfdata, "kpep_config_create", api.kpep_config_create) &&
                    bind(kperfdata, "kpep_config_free", api.kpep_config_free) &&
                    bind(kperfdata, "kpep_config_add_event", api.kpep_config_add_event) &&
                    bind(kperfdata, "kpep_config_force_counters", api.kpep_config_force_counters) &&
                    bind(kperfdata, "kpep_config_kpc", api.kpep_config_kpc) &&
                    bind(kperfdata, "kpep_config_kpc_count", api.kpep_config_kpc_count) &&
                    bind(kperfdata, "kpep_config_kpc_classes", api.kpep_config_kpc_classes) &&
                    bind(kperfdata, "kpep_config_kpc_map", api.kpep_config_kpc_map);
    if (!ok) reason = "the kperf frameworks lack an expected symbol";
    return ok;
}

struct EventSpec {
    const char* key;                          // name reported in results
    std::initializer_list<const char*> pmu;   // database names to try, in order
};

// Apple cores expose no L2 or last-level-cache miss event, so llc has only cycles and is
// reported as unsupported.
std::vector<EventSpec> events_for(CounterGroup group) {
    const EventSpec cycles{"cycles", {"FIXED_CYCLES"}};
    const EventSpec instructions{"instructions", {"FIXED_INSTRUCTIONS"}};
    switch (group) {
        case CounterGroup::core: return {cycles, instructions};
        case CounterGroup::branch:
            return {cycles, instructions, {"branches", {"INST_BRANCH"}},
                    {"branch_misses", {"BRANCH_MISPRED_NONSPEC"}}};
        case CounterGroup::l1d:
            return {cycles, {"l1d_load_misses", {"L1D_CACHE_MISS_LD_NONSPEC", "L1D_CACHE_MISS_LD"}},
                    {"dtlb_misses", {"L1D_TLB_MISS_NONSPEC", "L1D_TLB_MISS"}},
                    {"loads_stores", {"INST_LDST"}}};
        case CounterGroup::llc: return {cycles};
        case CounterGroup::mem:
            return {cycles, instructions, {"l1d_load_misses", {"L1D_CACHE_MISS_LD_NONSPEC", "L1D_CACHE_MISS_LD"}},
                    {"l1d_store_misses", {"L1D_CACHE_MISS_ST_NONSPEC", "L1D_CACHE_MISS_ST"}}};
    }
    return {cycles};
}

class KperfCounters final : public CounterBackend {
public:
    KperfCounters(Api api, kpep_db* db) : api_(api), db_(db) {}

    ~KperfCounters() override {
        disable();
        if (config_) api_.kpep_config_free(config_);
        api_.kpep_db_free(db_);
    }

    KperfCounters(const KperfCounters&) = delete;
    KperfCounters& operator=(const KperfCounters&) = delete;

    std::string_view name() const noexcept override { return "kperf"; }

    bool configure(CounterGroup group) override {
        disable();
        if (config_) api_.kpep_config_free(config_);
        config_ = nullptr;
        names_.clear();
        if (api_.kpep_config_create(db_, &config_) != 0) return false;
        if (api_.kpep_config_force_counters(config_) != 0) return false;

        for (const auto& spec : events_for(group)) {
            for (const char* pmu_name : spec.pmu) {
                kpep_event* ev = nullptr;
                if (api_.kpep_db_event(db_, pmu_name, &ev) == 0 && ev &&
                    api_.kpep_config_add_event(config_, &ev, 0, nullptr) == 0) {
                    names_.emplace_back(spec.key);
                    break;
                }
            }
        }
        if (names_.size() < 2) return false;

        std::size_t regs = 0;
        if (api_.kpep_config_kpc_classes(config_, &classes_) != 0 ||
            api_.kpep_config_kpc_count(config_, &regs) != 0 || regs > kMaxCounters ||
            api_.kpep_config_kpc_map(config_, map_.data(), sizeof(std::size_t) * map_.size()) != 0 ||
            api_.kpep_config_kpc(config_, config_regs_.data(), sizeof(kpc_config_t) * config_regs_.size()) != 0) {
            return false;
        }
        if (api_.kpc_force_all_ctrs_set(1) != 0) return false;
        forced_ = true;
        if ((classes_ & kClassConfigurable) && regs > 0 && api_.kpc_set_config(classes_, config_regs_.data()) != 0) {
            return false;
        }
        if (api_.kpc_set_counting(classes_) != 0 || api_.kpc_set_thread_counting(classes_) != 0) return false;
        return true;
    }

    void start() override { snapshot(before_); }
    void stop() override { snapshot(after_); }

    CounterValues read() override {
        CounterValues out;
        for (std::size_t i = 0; i < names_.size(); ++i) {
            const std::size_t slot = map_[i];
            out.emplace_back(names_[i], slot < kMaxCounters ? after_[slot] - before_[slot] : 0);
        }
        return out;
    }

private:
    void snapshot(std::array<std::uint64_t, kMaxCounters>& buf) {
        api_.kpc_get_thread_counters(0, static_cast<std::uint32_t>(buf.size()), buf.data());
    }

    void disable() {
        if (!forced_) return;
        api_.kpc_set_thread_counting(0);
        api_.kpc_set_counting(0);
        api_.kpc_force_all_ctrs_set(0);
        forced_ = false;
    }

    Api api_;
    kpep_db* db_;
    kpep_config* config_ = nullptr;
    std::uint32_t classes_ = 0;
    bool forced_ = false;
    std::vector<std::string> names_;
    std::array<std::size_t, kMaxCounters> map_{};
    std::array<kpc_config_t, kMaxCounters> config_regs_{};
    std::array<std::uint64_t, kMaxCounters> before_{};
    std::array<std::uint64_t, kMaxCounters> after_{};
};

}  // namespace

std::unique_ptr<CounterBackend> make_platform_counters(std::string_view preference, std::string& reason) {
    if (preference == "perf") {
        reason = "perf_event is Linux only";
        return nullptr;
    }
    Api api{};
    if (!load(api, reason)) return nullptr;
    int forced = 0;
    if (api.kpc_force_all_ctrs_get(&forced) != 0) {
        reason = "kperf needs root: run with sudo";
        return nullptr;
    }
    kpep_db* db = nullptr;
    if (api.kpep_db_create(nullptr, &db) != 0 || !db) {
        reason = "no PMU event database for this CPU under /usr/share/kpep";
        return nullptr;
    }
    return std::make_unique<KperfCounters>(api, db);
}

}  // namespace cachelab
