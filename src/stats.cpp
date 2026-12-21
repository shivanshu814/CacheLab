#include "cachelab/stats.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <vector>

namespace cachelab {

namespace {

double sorted_median(const std::vector<double>& v) {
    const std::size_t n = v.size();
    return n % 2 == 1 ? v[n / 2] : (v[n / 2 - 1] + v[n / 2]) / 2.0;
}

}  // namespace

double median_of(std::span<const double> samples) {
    if (samples.empty()) throw std::invalid_argument("median of no samples");
    std::vector<double> v(samples.begin(), samples.end());
    std::sort(v.begin(), v.end());
    return sorted_median(v);
}

Summary summarize(std::span<const double> samples) {
    if (samples.empty()) throw std::invalid_argument("summary of no samples");
    std::vector<double> v(samples.begin(), samples.end());
    std::sort(v.begin(), v.end());

    Summary s;
    s.count = v.size();
    s.min = v.front();
    s.max = v.back();
    s.median = sorted_median(v);

    double sum = 0;
    for (const double x : v) sum += x;
    s.mean = sum / static_cast<double>(s.count);

    if (s.count > 1) {
        double sq = 0;
        for (const double x : v) sq += (x - s.mean) * (x - s.mean);
        const double stddev = std::sqrt(sq / static_cast<double>(s.count - 1));
        s.cv = s.mean != 0 ? stddev / s.mean : 0;
    }

    std::vector<double> deviation(v.size());
    std::transform(v.begin(), v.end(), deviation.begin(), [&](double x) { return std::fabs(x - s.median); });
    std::sort(deviation.begin(), deviation.end());
    s.mad = sorted_median(deviation);
    s.rcv = s.median != 0 ? 1.4826 * s.mad / s.median : 0;
    return s;
}

}  // namespace cachelab
