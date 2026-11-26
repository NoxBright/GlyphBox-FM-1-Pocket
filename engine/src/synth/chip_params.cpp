#include "tracker/engine/synth/chip_params.hpp"

#include <algorithm>
#include <cstring>

namespace tracker::engine {

using model::Instrument;
using model::InstrumentType;
namespace ip = instrument_param;

bool isChip(InstrumentType t) noexcept
{
    return t == InstrumentType::Pulse || t == InstrumentType::Wave || t == InstrumentType::Noise;
}

EnvelopeParams readEnvelope(const Instrument& inst) noexcept
{
    EnvelopeParams e;
    e.attack = inst.params[ip::kAttack];
    e.decay = inst.params[ip::kDecay];
    e.sustain = static_cast<std::uint8_t>(0xFF - inst.params[ip::kSustainDrop]);
    e.release = inst.params[ip::kRelease];
    e.repeat = inst.params[ip::kEnvRepeat] != 0;
    return e;
}

void writeEnvelope(Instrument& inst, const EnvelopeParams& e) noexcept
{
    inst.params[ip::kAttack] = e.attack;
    inst.params[ip::kDecay] = e.decay;
    inst.params[ip::kSustainDrop] = static_cast<std::uint8_t>(0xFF - e.sustain);
    inst.params[ip::kRelease] = e.release;
    inst.params[ip::kEnvRepeat] = e.repeat ? std::uint8_t{1} : std::uint8_t{0};
}

int chipParamOffset(InstrumentType t, int field) noexcept
{
    switch (t) {
    case InstrumentType::Pulse: return field >= 0 && field <= 3 ? ip::kPulse + field : -1;
    case InstrumentType::Wave:
        return field == 0 ? ip::kWave : field == 1 ? ip::kWave + 1 : field == 3 ? ip::kWave + 2 : field == 4 ? ip::kWave + 3 : -1;
    case InstrumentType::Noise: return field == 0 ? ip::kNoise : field == 1 ? ip::kNoise + 1 : field == 3 ? ip::kNoise + 2 : -1;
    default: return -1;
    }
}

ChipParams readChipParams(const Instrument& inst) noexcept
{
    ChipParams p;
    if (!isChip(inst.type)) {
        return p;
    }
    auto at = [&](int field) { return inst.params[static_cast<std::size_t>(chipParamOffset(inst.type, field))]; };
    p.volume = at(0);
    p.shape = at(1);
    p.sweep = inst.type == InstrumentType::Pulse ? static_cast<std::int8_t>(at(2)) : std::int8_t{0};
    p.fineTune = static_cast<std::int8_t>(at(3));
    p.crush = inst.params[ip::kCrush];
    if (inst.type == InstrumentType::Wave) {
        p.shape = static_cast<std::uint8_t>(std::min<int>(p.shape, kWaveChoices - 1));
        p.morph = at(4);
    } else if (inst.type == InstrumentType::Noise) {
        p.shape = static_cast<std::uint8_t>(std::min<int>(p.shape, static_cast<int>(NoiseMode::Count) - 1));
    }
    return p;
}

void writeChipParams(Instrument& inst, const ChipParams& p) noexcept
{
    if (!isChip(inst.type)) {
        return;
    }
    auto put = [&](int field, std::uint8_t v) {
        const int o = chipParamOffset(inst.type, field);
        if (o >= 0) {
            inst.params[static_cast<std::size_t>(o)] = v;
        }
    };
    put(0, p.volume);
    put(1, p.shape);
    put(2, static_cast<std::uint8_t>(p.sweep));
    put(3, static_cast<std::uint8_t>(p.fineTune));
    put(4, p.morph);
    inst.params[ip::kCrush] = p.crush;
}

bool chipRegionEmpty(const Instrument& inst, InstrumentType t) noexcept
{
    for (int field = 0; field < 5; ++field) {
        const int o = chipParamOffset(t, field);
        if (o >= 0 && inst.params[static_cast<std::size_t>(o)] != 0) {
            return false;
        }
    }
    return true;
}

Instrument makeChipInstrument(InstrumentType type, std::string_view name) noexcept
{
    Instrument inst;
    inst.type = type;
    if (!name.empty()) { // an empty string_view may hold a null pointer
        std::memcpy(inst.name.data(), name.data(), std::min(name.size(), inst.name.size()));
    }
    ChipParams p;
    p.shape = type == InstrumentType::Pulse ? std::uint8_t{0x80} : std::uint8_t{0};
    writeChipParams(inst, p);
    return inst;
}

} // namespace tracker::engine
