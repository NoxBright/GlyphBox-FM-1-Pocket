#include "tracker/engine/sample/sinc_tables.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace tracker::engine {

namespace {

// The modified Bessel function of the first kind, order 0 (series form).
double besselI0(double x) noexcept
{
    double sum = 1.0;
    double term = 1.0;
    const double q = x * x / 4.0;
    for (int k = 1; k < 64; ++k) {
        term *= q / (static_cast<double>(k) * static_cast<double>(k));
        sum += term;
        if (term < sum * 1e-17) {
            break;
        }
    }
    return sum;
}

} // namespace

const SincTables& SincTables::instance()
{
    static const SincTables tables;
    return tables;
}

int SincTables::levelFor(double increment) noexcept
{
    if (increment <= 1.0) {
        return 0;
    }
    const int k = static_cast<int>(std::ceil(4.0 * std::log2(increment) - 1e-9));
    return std::clamp(k, 0, kLevels - 1);
}

double SincTables::cutoff(int level) noexcept
{
    return std::exp2(-static_cast<double>(level) / 4.0);
}

SincTables::SincTables() : data_(static_cast<std::size_t>(kLevels) * (kPhases + 1) * kTaps)
{
    const double i0Beta = besselI0(kBeta);
    for (int level = 0; level < kLevels; ++level) {
        const double c = cutoff(level);
        for (int phase = 0; phase <= kPhases; ++phase) {
            float* out = data_.data() + (static_cast<std::size_t>(level) * (kPhases + 1) + static_cast<std::size_t>(phase)) * kTaps;
            if (level == 0 && (phase == 0 || phase == kPhases)) {
                // The full band at an integer position: exactly the source frame.
                std::fill(out, out + kTaps, 0.0f);
                out[phase == 0 ? kHalf - 1 : kHalf] = 1.0f;
                continue;
            }
            const double t = static_cast<double>(phase) / kPhases;
            double h[kTaps];
            double sum = 0.0;
            for (int j = 0; j < kTaps; ++j) {
                const double x = static_cast<double>(j - (kHalf - 1)) - t; // distance from the position
                const double r = x / kHalf;
                const double w = std::fabs(r) >= 1.0 ? 0.0 : besselI0(kBeta * std::sqrt(1.0 - r * r)) / i0Beta;
                const double a = std::numbers::pi * c * x;
                const double sinc = std::fabs(a) < 1e-12 ? 1.0 : std::sin(a) / a;
                h[j] = c * sinc * w;
                sum += h[j];
            }
            for (int j = 0; j < kTaps; ++j) {
                out[j] = static_cast<float>(h[j] / sum);
            }
        }
    }
}

} // namespace tracker::engine
