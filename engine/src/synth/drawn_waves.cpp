#include "tracker/engine/synth/drawn_waves.hpp"

#include "tracker/engine/engine.hpp"

#include <algorithm>
#include <cmath>

namespace tracker::engine {

namespace {

constexpr double kPi = 3.14159265358979323846;

} // namespace

std::unique_ptr<DrawnWaveTables> DrawnWaveTables::build(const model::DrawnWave& wave)
{
    constexpr int N = model::kWaveLength;
    constexpr int H = N / 2; // harmonics 1..32
    auto t = std::make_unique<DrawnWaveTables>();
    t->frames = wave.framesInUse();
    t->data.assign(static_cast<std::size_t>(t->frames) * kLevels * kSize, 0.0f);

    std::vector<double> sine(kSize);
    for (int k = 0; k < kSize; ++k) {
        sine[static_cast<std::size_t>(k)] = std::sin(2.0 * kPi * k / kSize);
    }
    std::vector<double> sum(kSize);
    for (int f = 0; f < t->frames; ++f) {
        const auto& points = wave.frames[static_cast<std::size_t>(f)];
        // Harmonic h: x(n) = sum a_h cos(2 pi h n / N) + b_h sin(2 pi h n / N).
        double a[H + 1] = {};
        double b[H + 1] = {};
        for (int h = 1; h <= H; ++h) {
            for (int n = 0; n < N; ++n) {
                const double x = static_cast<double>(points[static_cast<std::size_t>(n)]) / 127.0;
                const double w = 2.0 * kPi * h * n / N;
                a[h] += x * std::cos(w);
                b[h] += x * std::sin(w);
            }
            const double scale = h == H ? 1.0 / N : 2.0 / N; // the Nyquist term has no sine part
            a[h] *= scale;
            b[h] = h == H ? 0.0 : b[h] * scale;
        }
        std::fill(sum.begin(), sum.end(), 0.0);
        int done = 0;
        for (int level = 0; level < kLevels; ++level) {
            const int top = 1 << level;
            for (int h = done + 1; h <= top; ++h) {
                if (a[h] == 0.0 && b[h] == 0.0) {
                    continue;
                }
                for (int n = 0; n < kSize; ++n) {
                    const int k = (h * n) & (kSize - 1);
                    sum[static_cast<std::size_t>(n)] += b[h] * sine[static_cast<std::size_t>(k)] +
                                                        a[h] * sine[static_cast<std::size_t>((k + kSize / 4) & (kSize - 1))];
                }
            }
            done = top;
            float* out = t->data.data() + (static_cast<std::size_t>(f) * kLevels + static_cast<std::size_t>(level)) * kSize;
            for (int n = 0; n < kSize; ++n) {
                out[n] = static_cast<float>(sum[static_cast<std::size_t>(n)]);
            }
        }
    }
    return t;
}

int DrawnWaveTables::levelFor(double cyclesPerSample) noexcept
{
    int level = kLevels - 1;
    while (level > 0 && static_cast<double>(1 << level) * cyclesPerSample >= 0.45) {
        --level;
    }
    return level;
}

WaveHost::WaveHost(Engine* engine) : engine_(engine) {}

void WaveHost::sync(const model::Song& song)
{
    for (int w = 0; w < model::kWaveCount; ++w) {
        const model::DrawnWave& want = song.waves[static_cast<std::size_t>(w)];
        if (valid_[static_cast<std::size_t>(w)] && built_[static_cast<std::size_t>(w)] == want) {
            continue;
        }
        if (retiring_.size() >= kMaxInFlight) {
            collect();
            if (retiring_.size() >= kMaxInFlight) {
                return; // the engine has not caught up: try again next frame
            }
        }
        std::unique_ptr<DrawnWaveTables> made = DrawnWaveTables::build(want);
        std::unique_ptr<DrawnWaveTables>& slot = current_[static_cast<std::size_t>(w)];
        if (engine_ != nullptr) {
            if (!engine_->postWave(static_cast<std::uint8_t>(w), made.get())) {
                return; // queue full: try again next frame
            }
            if (slot) {
                retiring_.push_back(std::move(slot));
            }
        }
        slot = std::move(made);
        built_[static_cast<std::size_t>(w)] = want;
        valid_[static_cast<std::size_t>(w)] = true;
    }
}

void WaveHost::collect()
{
    if (engine_ == nullptr) {
        return;
    }
    const DrawnWaveTables* back = nullptr;
    while (engine_->popRetiredWave(back)) {
        const auto it = std::find_if(retiring_.begin(), retiring_.end(), [&](const auto& t) { return t.get() == back; });
        if (it != retiring_.end()) {
            retiring_.erase(it);
        }
    }
}

const DrawnWaveTables* WaveHost::get(int wave) const noexcept
{
    if (wave < 0 || wave >= model::kWaveCount) {
        return nullptr;
    }
    return current_[static_cast<std::size_t>(wave)].get();
}

} // namespace tracker::engine
