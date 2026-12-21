#include <charconv>
#include <regex>
#include <string>

#include "cachelab/runner.hpp"

namespace cachelab {

std::string_view cli_usage() noexcept {
    return R"(usage: cachelab [options]

  --filter REGEX           run cases whose "experiment/case" matches (default: all)
  --list                   list matching cases and their sweep points, then exit
  --reps N                 samples per point (default 15)
  --min-time-ms X          minimum duration of one sample (default 50)
  --noise X                robust CV above X marks a result noisy (default 0.03)
  --counters GROUPS        auto | none | comma list of core,branch,l1d,llc,mem (default auto)
  --counter-backend NAME   auto | kperf | perf | none (default auto)
  --qos CLASS              interactive | background | none (default interactive; macOS only)
  --out PATH               write results as JSON Lines to PATH
  --machine-id ID          override the machine id derived from CPU and memory
  --quick                  first two points per case, 2 reps, 1 ms samples: a smoke test
  --validate               run each case's self-check and fail if any check fails
  --help                   show this message
)";
}

namespace {

template <class T>
bool parse_number(std::string_view s, T& out) {
    const auto [ptr, ec] = std::from_chars(s.data(), s.data() + s.size(), out);
    return ec == std::errc{} && ptr == s.data() + s.size();
}

bool parse_double(std::string_view s, double& out) {
    try {
        std::size_t used = 0;
        out = std::stod(std::string(s), &used);
        return used == s.size();
    } catch (const std::exception&) {
        return false;
    }
}

}  // namespace

CliResult parse_cli(const std::vector<std::string_view>& args) {
    CliResult r;
    auto& o = r.options;
    for (std::size_t i = 0; i < args.size(); ++i) {
        std::string_view arg = args[i];
        std::string_view value;
        bool has_inline_value = false;
        if (const auto eq = arg.find('='); arg.rfind("--", 0) == 0 && eq != std::string_view::npos) {
            value = arg.substr(eq + 1);
            arg = arg.substr(0, eq);
            has_inline_value = true;
        }
        auto take = [&](std::string_view& v) {
            if (has_inline_value) {
                v = value;
                return true;
            }
            if (i + 1 >= args.size()) {
                r.error = std::string(arg) + " needs a value";
                return false;
            }
            v = args[++i];
            return true;
        };
        auto flag = [&]() {
            if (has_inline_value) r.error = std::string(arg) + " takes no value";
            return !has_inline_value;
        };

        std::string_view v;
        if (arg == "--help" || arg == "-h") {
            r.help = true;
        } else if (arg == "--list") {
            if (!flag()) return r;
            o.list = true;
        } else if (arg == "--quick") {
            if (!flag()) return r;
            o.quick = true;
        } else if (arg == "--validate") {
            if (!flag()) return r;
            o.validate = true;
        } else if (arg == "--filter") {
            if (!take(v)) return r;
            try {
                std::regex check{std::string(v)};
            } catch (const std::regex_error&) {
                r.error = "--filter is not a valid regular expression: " + std::string(v);
                return r;
            }
            o.filter = v;
        } else if (arg == "--reps") {
            if (!take(v)) return r;
            if (!parse_number(v, o.reps) || o.reps < 1 || o.reps > 10'000) {
                r.error = "--reps must be an integer from 1 to 10000";
                return r;
            }
        } else if (arg == "--min-time-ms") {
            if (!take(v)) return r;
            if (!parse_double(v, o.min_time_ms) || !(o.min_time_ms > 0) || o.min_time_ms > 600'000) {
                r.error = "--min-time-ms must be a number above 0 and at most 600000";
                return r;
            }
        } else if (arg == "--noise") {
            if (!take(v)) return r;
            if (!parse_double(v, o.noise_threshold) || !(o.noise_threshold > 0)) {
                r.error = "--noise must be a number above 0";
                return r;
            }
        } else if (arg == "--counters") {
            if (!take(v)) return r;
            o.counter_groups.clear();
            o.counters_auto = v == "auto";
            if (!o.counters_auto && v != "none") {
                std::size_t start = 0;
                while (start <= v.size()) {
                    const auto comma = v.find(',', start);
                    const auto name = v.substr(start, comma == std::string_view::npos ? v.npos : comma - start);
                    const auto group = parse_counter_group(name);
                    if (!group) {
                        r.error = "unknown counter group: " + std::string(name);
                        return r;
                    }
                    o.counter_groups.push_back(*group);
                    if (comma == std::string_view::npos) break;
                    start = comma + 1;
                }
            }
        } else if (arg == "--counter-backend") {
            if (!take(v)) return r;
            if (v != "auto" && v != "kperf" && v != "perf" && v != "none") {
                r.error = "--counter-backend must be auto, kperf, perf or none";
                return r;
            }
            o.counter_backend = v;
        } else if (arg == "--qos") {
            if (!take(v)) return r;
            const auto q = parse_qos(v);
            if (!q) {
                r.error = "--qos must be interactive, background or none";
                return r;
            }
            o.qos = *q;
        } else if (arg == "--out") {
            if (!take(v)) return r;
            if (v.empty()) {
                r.error = "--out needs a path";
                return r;
            }
            o.out_path = v;
        } else if (arg == "--machine-id") {
            if (!take(v)) return r;
            if (v.empty()) {
                r.error = "--machine-id cannot be empty";
                return r;
            }
            o.machine_id = v;
        } else {
            r.error = "unknown option: " + std::string(args[i]);
            return r;
        }
    }
    return r;
}

}  // namespace cachelab
