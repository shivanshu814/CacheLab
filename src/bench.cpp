#include "cachelab/bench.hpp"

#include <string>

namespace cachelab {

std::vector<std::int64_t> pow2_range(std::int64_t lo, std::int64_t hi) {
    if (lo <= 0 || lo > hi) throw std::invalid_argument("pow2_range needs 0 < lo <= hi");
    std::vector<std::int64_t> out;
    for (std::int64_t v = lo; v <= hi; v *= 2) {
        out.push_back(v);
        if (v > hi / 2) break;
    }
    return out;
}

std::vector<std::int64_t> linear_range(std::int64_t lo, std::int64_t hi, std::int64_t step) {
    if (step <= 0 || lo > hi) throw std::invalid_argument("linear_range needs step > 0 and lo <= hi");
    std::vector<std::int64_t> out;
    for (std::int64_t v = lo; v <= hi; v += step) {
        out.push_back(v);
        if (v > hi - step) break;
    }
    return out;
}

std::int64_t State::param(std::string_view name) const {
    for (const auto& [key, value] : params_) {
        if (key == name) return value;
    }
    throw std::out_of_range("no parameter named " + std::string(name));
}

std::size_t State::size_param(std::string_view name) const {
    const std::int64_t v = param(name);
    if (v < 0) throw std::out_of_range("parameter " + std::string(name) + " is negative");
    return static_cast<std::size_t>(v);
}

Case& Case::sweep(std::string param, std::vector<std::int64_t> values) {
    if (values.empty()) throw std::invalid_argument("sweep " + param + " has no values");
    for (const auto& [existing, ignored] : sweeps_) {
        if (existing == param) throw std::invalid_argument("sweep " + param + " declared twice");
    }
    sweeps_.emplace_back(std::move(param), std::move(values));
    return *this;
}

std::vector<Params> Case::points() const {
    std::vector<Params> out{Params{}};
    for (const auto& [param, values] : sweeps_) {
        std::vector<Params> next;
        next.reserve(out.size() * values.size());
        for (const auto& prefix : out) {
            for (const std::int64_t v : values) {
                Params p = prefix;
                p.emplace_back(param, v);
                next.push_back(std::move(p));
            }
        }
        out = std::move(next);
    }
    return out;
}

namespace {

std::vector<std::unique_ptr<Case>>& storage() {
    static std::vector<std::unique_ptr<Case>> cases;
    return cases;
}

}  // namespace

Case& Registry::add(std::string experiment, std::string name) {
    for (const auto& c : storage()) {
        if (c->experiment() == experiment && c->name() == name) {
            throw std::logic_error("case registered twice: " + experiment + "/" + name);
        }
    }
    storage().push_back(std::make_unique<Case>(std::move(experiment), std::move(name)));
    return *storage().back();
}

const std::vector<std::unique_ptr<Case>>& Registry::cases() { return storage(); }

}  // namespace cachelab
