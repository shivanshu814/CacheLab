#pragma once

#include <cstddef>
#include <span>

namespace cachelab {

struct Summary {
    std::size_t count = 0;
    double median = 0;
    double min = 0;
    double max = 0;
    double mean = 0;
    double mad = 0;  // median absolute deviation from the median
    double cv = 0;   // sample standard deviation / mean
    double rcv = 0;  // robust CV: 1.4826 * MAD / median, insensitive to a few outliers
};

// Throws std::invalid_argument for an empty span.
Summary summarize(std::span<const double> samples);

double median_of(std::span<const double> samples);

}  // namespace cachelab
