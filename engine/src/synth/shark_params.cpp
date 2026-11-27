#include "tracker/engine/synth/shark_params.hpp"

#include "tracker/engine/synth/ceph_params.hpp"

#include <algorithm>
#include <cmath>

namespace tracker::engine {

bool convertCephSuper(model::Song& song, int instrument) noexcept
{
    if (instrument < 0 || instrument >= model::kInstrumentCount) {
        return false;
    }
    model::Instrument& inst = song.instruments[static_cast<std::size_t>(instrument)];
    namespace cp = ceph_param;
    if (inst.type != model::InstrumentType::Ceph || inst.params[cp::kModel] != kCephRetiredSuper) {
        return false;
    }
    const double t = inst.params[cp::kTimbre] / 255.0;
    const double c = inst.params[cp::kColor] / 255.0;
    model::SharkParams s = sharkDefaults();
    s.volume = inst.params[cp::kVolume];
    s.voices = 5;
    // SUPER spread its saws 0.65 t^2 semitones; SHARK spreads (d/FF)^2: d = FF t sqrt(0.65).
    s.detune = static_cast<std::uint8_t>(std::clamp(std::lround(255.0 * t * std::sqrt(0.65)), 0L, 255L));
    // SUPER's side saws: 0.15 + 0.85 COLOR of the centre one; SHARK's MIX is that level.
    s.mix = static_cast<std::uint8_t>(std::clamp(std::lround(255.0 * (0.15 + 0.85 * c)), 0L, 255L));
    s.spread = 0x99; // SUPER's outer saws sat at 80 % / 20 %: 0.6 of the way out
    s.fineTune = static_cast<std::int8_t>(inst.params[cp::kFine]);
    song.sharks[static_cast<std::size_t>(instrument)] = s;
    inst.type = model::InstrumentType::Shark;
    inst.params[cp::kModel] = static_cast<std::uint8_t>(CephModel::Chord); // a valid model if it turns back into CEPH
    return true;
}

} // namespace tracker::engine
