#include "cachelab/runner.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <fstream>
#include <regex>
#include <string>

#include "cachelab/bench.hpp"
#include "cachelab/env.hpp"
#include "cachelab/json.hpp"
#include "cachelab/stats.hpp"
#include "cachelab/timer.hpp"

namespace cachelab {

namespace {

struct PointResult {
    std::uint64_t n = 0;
    int reps = 0;
    Summary time;
    std::vector<std::pair<std::string, double>> counters_per_op;
    std::vector<std::string> unsupported_groups;
    double bytes_per_op = 0;
    bool validated = false;
    bool valid = true;
    std::string error;
};

std::uint64_t time_run(const Case& c, State& s, std::uint64_t n) {
    const std::uint64_t t0 = now_ns();
    c.run_fn()(s, n);
    return now_ns() - t0;
}

std::uint64_t ops_limit(std::uint64_t granularity, std::uint64_t max_ops) {
    return std::max(granularity, max_ops / granularity * granularity);
}

// Grows n until one run of n ops lasts at least min_time_ns. The runs double as warm-up.
std::uint64_t calibrate(const Case& c, State& s, std::uint64_t min_time_ns, std::uint64_t granularity) {
    const std::uint64_t limit = ops_limit(granularity, c.max_ops());
    std::uint64_t n = granularity;
    while (true) {
        const std::uint64_t dt = time_run(c, s, n);
        if (dt >= min_time_ns || n >= limit) return n;
        n = detail::next_calibration_ops(n, dt, min_time_ns, granularity, c.max_ops());
    }
}

PointResult measure(const Case& c, State& s, const RunOptions& o, CounterBackend& counters, bool counters_live) {
    PointResult r;
    const double min_time_ms = o.quick ? std::min(o.min_time_ms, 1.0) : o.min_time_ms;
    r.reps = o.quick ? std::min(o.reps, 2) : o.reps;
    const std::uint64_t granularity = c.granularity_fn() ? std::max<std::uint64_t>(1, c.granularity_fn()(s)) : 1;
    r.n = calibrate(c, s, static_cast<std::uint64_t>(min_time_ms * 1e6), granularity);

    std::vector<CounterGroup> groups;
    if (counters_live) groups = o.counters_auto ? c.counter_groups() : o.counter_groups;

    bool timed = false;
    std::vector<double> time_samples;
    auto pass = [&](bool with_counters) {
        std::vector<std::vector<std::pair<std::string, std::uint64_t>>> per_rep;
        std::vector<double> samples;
        for (int rep = 0; rep < r.reps; ++rep) {
            if (with_counters) counters.start();
            const std::uint64_t t0 = now_ns();
            c.run_fn()(s, r.n);
            const std::uint64_t t1 = now_ns();
            if (with_counters) {
                counters.stop();
                per_rep.push_back(counters.read());
            }
            samples.push_back(static_cast<double>(t1 - t0) / static_cast<double>(r.n));
        }
        if (!timed) {
            time_samples = std::move(samples);
            timed = true;
        }
        if (!per_rep.empty()) {
            for (std::size_t e = 0; e < per_rep.front().size(); ++e) {
                std::vector<double> v;
                for (const auto& rep : per_rep) {
                    if (e < rep.size()) v.push_back(static_cast<double>(rep[e].second) / static_cast<double>(r.n));
                }
                const auto& name = per_rep.front()[e].first;
                const bool seen = std::any_of(r.counters_per_op.begin(), r.counters_per_op.end(),
                                              [&](const auto& kv) { return kv.first == name; });
                if (!seen && !v.empty()) r.counters_per_op.emplace_back(name, median_of(v));
            }
        }
    };

    for (const auto g : groups) {
        if (counters.configure(g)) {
            pass(true);
        } else {
            r.unsupported_groups.emplace_back(to_string(g));
        }
    }
    if (!timed) pass(false);

    r.time = summarize(time_samples);
    if (c.bytes_fn()) r.bytes_per_op = c.bytes_fn()(s);
    if (o.validate && c.validate_fn()) {
        r.validated = true;
        r.valid = c.validate_fn()(s);
    }
    return r;
}

std::string format_params(const Params& p) {
    std::string out;
    for (const auto& [k, v] : p) {
        if (!out.empty()) out += ' ';
        out += k + "=" + std::to_string(v);
    }
    return out;
}

double counter(const PointResult& r, std::string_view name) {
    for (const auto& [k, v] : r.counters_per_op) {
        if (k == name) return v;
    }
    return NAN;
}

JsonObject result_json(const Case& c, const State& s, const PointResult& r, double noise) {
    JsonObject params;
    for (const auto& [k, v] : s.params()) params.add(k, v);
    JsonObject o;
    o.add("type", "result").add("experiment", c.experiment()).add("case", c.name()).add("params", params);
    if (!r.error.empty()) {
        o.add("error", r.error);
        return o;
    }
    JsonObject t;
    t.add("median", r.time.median).add("min", r.time.min).add("max", r.time.max).add("mad", r.time.mad);
    o.add("n", r.n).add("reps", r.reps).add("ns_per_op", t).add("cv", r.time.cv).add("rcv", r.time.rcv);
    o.add("noisy", r.time.rcv > noise);
    if (r.bytes_per_op > 0) o.add("gb_per_s", r.bytes_per_op / r.time.median);
    if (r.counters_per_op.empty()) {
        o.add("counters_per_op", "unavailable");
    } else {
        JsonObject cpo;
        for (const auto& [k, v] : r.counters_per_op) cpo.add(k, v);
        o.add("counters_per_op", cpo);
        const double cycles = counter(r, "cycles");
        const double instructions = counter(r, "instructions");
        if (cycles > 0 && !std::isnan(instructions)) o.add("ipc", instructions / cycles);
    }
    if (!r.unsupported_groups.empty()) {
        std::string joined;
        for (const auto& g : r.unsupported_groups) joined += (joined.empty() ? "" : ",") + g;
        o.add("unsupported_counter_groups", joined);
    }
    if (!s.notes().empty()) {
        JsonObject notes;
        for (const auto& [k, v] : s.notes()) notes.add(k, v);
        o.add("notes", notes);
    }
    if (r.validated) o.add("valid", r.valid);
    return o;
}

void print_result(const Case& c, const State& s, const PointResult& r, double noise) {
    std::printf("%-42s %-26s ", c.full_name().c_str(), format_params(s.params()).c_str());
    if (!r.error.empty()) {
        std::printf("ERROR %s\n", r.error.c_str());
        return;
    }
    std::printf("%11.3f ns/op  rcv %5.1f%%", r.time.median, r.time.rcv * 100);
    if (r.bytes_per_op > 0) std::printf("  %8.2f GB/s", r.bytes_per_op / r.time.median);
    const double cycles = counter(r, "cycles");
    const double instructions = counter(r, "instructions");
    if (!std::isnan(cycles)) std::printf("  %8.2f cyc/op", cycles);
    if (cycles > 0 && !std::isnan(instructions)) std::printf("  ipc %4.2f", instructions / cycles);
    if (r.time.rcv > noise) std::printf("  NOISY");
    if (r.validated && !r.valid) std::printf("  INVALID");
    std::printf("\n");
}

}  // namespace

int run(const RunOptions& o) {
    const std::regex filter(o.filter);
    std::vector<const Case*> selected;
    for (const auto& c : Registry::cases()) {
        if (o.filter.empty() || std::regex_search(c->full_name(), filter)) selected.push_back(c.get());
    }
    if (selected.empty()) {
        std::fprintf(stderr, "no case matches \"%s\"\n", o.filter.c_str());
        return 2;
    }
    if (o.list) {
        for (const Case* c : selected) std::printf("%s  (%zu points)\n", c->full_name().c_str(), c->points().size());
        return 0;
    }

    const bool qos_applied = apply_qos(o.qos);
    std::string reason;
    auto counters = make_counter_backend(o.counter_backend, reason);
    const bool counters_live = counters->name() != "unavailable";

    Environment env = capture_environment();
    if (!o.machine_id.empty()) env.machine_id = o.machine_id;
    env.counters = std::string(counters->name());
    env.qos = std::string(to_string(o.qos)) + (qos_applied ? "" : " (not applied)");

    std::ofstream out;
    if (!o.out_path.empty()) {
        const std::filesystem::path path(o.out_path);
        std::error_code ec;
        if (path.has_parent_path()) std::filesystem::create_directories(path.parent_path(), ec);
        out.open(path, std::ios::trunc);
        if (!out) {
            std::fprintf(stderr, "cannot write %s\n", o.out_path.c_str());
            return 2;
        }
        out << to_json(env).str() << '\n';
    }

    std::printf("%s | %s | %s | %s\n", env.machine_id.c_str(), env.cpu.c_str(), env.variant.c_str(), env.flags.c_str());
    std::printf("counters: %s%s%s | qos: %s | timer: %llu ns resolution, %.1f ns per read\n\n", env.counters.c_str(),
                counters_live ? "" : " - ", counters_live ? "" : reason.c_str(), env.qos.c_str(),
                static_cast<unsigned long long>(env.timer_resolution_ns), env.timer_overhead_ns);

    bool failed = false;
    for (const Case* c : selected) {
        if (!c->run_fn()) {
            std::fprintf(stderr, "%s has no run function\n", c->full_name().c_str());
            failed = true;
            continue;
        }
        auto points = c->points();
        if (o.quick && points.size() > 2) points.resize(2);
        for (auto& params : points) {
            State s(std::move(params));
            PointResult r;
            try {
                if (c->setup_fn()) c->setup_fn()(s);
                r = measure(*c, s, o, *counters, counters_live);
                if (c->teardown_fn()) c->teardown_fn()(s);
            } catch (const std::exception& e) {
                r.error = e.what();
            }
            if (!r.error.empty() || (r.validated && !r.valid)) failed = true;
            print_result(*c, s, r, o.noise_threshold);
            if (out) out << result_json(*c, s, r, o.noise_threshold).str() << '\n';
            s.reset_fixture();
        }
    }
    if (out) {
        out.flush();
        if (!out) {
            std::fprintf(stderr, "error writing %s\n", o.out_path.c_str());
            return 2;
        }
    }
    return failed ? 1 : 0;
}

namespace detail {

std::uint64_t next_calibration_ops(std::uint64_t n, std::uint64_t elapsed_ns, std::uint64_t min_time_ns,
                                   std::uint64_t granularity, std::uint64_t max_ops) {
    if (granularity == 0) granularity = 1;
    const std::uint64_t limit = ops_limit(granularity, max_ops);
    double factor = elapsed_ns > 0 ? 1.25 * static_cast<double>(min_time_ns) / static_cast<double>(elapsed_ns) : 16.0;
    factor = std::clamp(factor, 2.0, 16.0);
    const double next = std::ceil(static_cast<double>(n) * factor / static_cast<double>(granularity)) *
                        static_cast<double>(granularity);
    return next >= static_cast<double>(limit) ? limit : static_cast<std::uint64_t>(next);
}

}  // namespace detail

}  // namespace cachelab
