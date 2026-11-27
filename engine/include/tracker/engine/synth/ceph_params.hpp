#pragma once

// Settings of the CEPH multi-engine macro synth instrument. They live in the
// 7 unused bytes of the instrument's 48-byte parameter block so switching type
// preserves every v1 instrument's settings (see chip_params.hpp & midi_params.hpp):
//
//   byte 27  volume     00-FF (default C0)
//   byte 28  model      00-07 (CHORD, FOLD, SYNC, -, FM2, PLUCK, FORMANT, RING; 03 was SUPER, now
//                       the SHARK instrument: decision 0073)
//   byte 29  timbre     00-FF (primary tonal axis, default 80)
//   byte 30  color      00-FF (secondary tonal axis, default 40)
//   byte 31  mod        signed int8_t (-128..+127): internal mod-env depth on TIMBRE
//   byte 46  modDecay   00-FF: internal mod-env decay time (default 40)
//   byte 47  fine       signed int8_t (-128..+127): fine tune in 1/128 semitone
//
// Shared bytes 32-38 (ADSR envelope, crush, table, repeat) apply as for chip instruments.

#include "tracker/engine/model/song.hpp"

#include <array>
#include <cstdint>
#include <string_view>

namespace tracker::engine {

enum class CephModel : std::uint8_t {
    Chord = 0,
    Fold,
    Sync,
    Retired, // 03: was SUPER; a file's CEPH set to it loads as a SHARK (decision 0073)
    Fm2,
    Pluck,
    Formant,
    Ring,
    Count
};

inline constexpr int kCephModelCount = static_cast<int>(CephModel::Count); // the byte's range, 03 included
inline constexpr std::uint8_t kCephRetiredSuper = static_cast<std::uint8_t>(CephModel::Retired);
inline constexpr std::array<std::string_view, kCephModelCount> kCephModelNames = {
    "CHORD", "FOLD", "SYNC", "CHORD", "FM2", "PLUCK", "FORMANT", "RING"};

// The models CEPH plays: every byte value but the retired 03.
constexpr bool cephModelPlays(int model) noexcept { return model >= 0 && model < kCephModelCount && model != kCephRetiredSuper; }
// The next model that plays from `model`, `step` (+1 or -1) at a time, staying in range.
constexpr int cephNextModel(int model, int step) noexcept
{
    int m = model + step;
    if (m == kCephRetiredSuper) {
        m += step;
    }
    return m < 0 || m >= kCephModelCount ? model : m;
}

namespace ceph_param {
inline constexpr int kVolume = 27;
inline constexpr int kModel = 28;
inline constexpr int kTimbre = 29;
inline constexpr int kColor = 30;
inline constexpr int kMod = 31;
inline constexpr int kModDecay = 46;
inline constexpr int kFine = 47;
} // namespace ceph_param

struct CephParams {
    std::uint8_t volume = 0xC0;
    CephModel model = CephModel::Chord;
    std::uint8_t timbre = 0x80;
    std::uint8_t color = 0x40;
    std::int8_t mod = 0;
    std::uint8_t modDecay = 0x40;
    std::int8_t fineTune = 0;
    std::uint8_t crush = 0; // shared byte 36
    bool operator==(const CephParams&) const = default;
};

// Decay time in seconds for CEPH's internal modulation envelope (00 = 5 ms .. FF = 4 s).
constexpr double cephModDecaySeconds(std::uint8_t v) noexcept
{
    const double x = static_cast<double>(v) / 255.0;
    return 0.005 + x * x * 4.0;
}

std::string_view cephModelName(CephModel m) noexcept;
std::string_view cephTimbreLabel(CephModel m) noexcept;
std::string_view cephColorLabel(CephModel m) noexcept;

CephParams readCephParams(const model::Instrument& inst) noexcept;
void writeCephParams(model::Instrument& inst, const CephParams& p) noexcept;

// True if CEPH's 7 parameter bytes are all zero (never used as CEPH yet).
bool cephRegionEmpty(const model::Instrument& inst) noexcept;

} // namespace tracker::engine
