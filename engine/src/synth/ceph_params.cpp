#include "tracker/engine/synth/ceph_params.hpp"

#include "tracker/engine/synth/chip_params.hpp"

#include <algorithm>

namespace tracker::engine {

std::string_view cephModelName(CephModel m) noexcept
{
    const int i = static_cast<int>(m);
    return i >= 0 && i < kCephModelCount ? kCephModelNames[static_cast<std::size_t>(i)] : "CHORD";
}

std::string_view cephTimbreLabel(CephModel m) noexcept
{
    switch (m) {
    case CephModel::Chord: return "CHORD TYPE";
    case CephModel::Fold: return "WAVEFOLD AMOUNT";
    case CephModel::Sync: return "SYNC RATIO";
    case CephModel::Super: return "DETUNE SPREAD";
    case CephModel::Fm2: return "FM INDEX";
    case CephModel::Pluck: return "STRING DAMPING";
    case CephModel::Formant: return "VOWEL MORPH";
    case CephModel::Ring: return "MOD RATIO";
    default: return "TIMBRE";
    }
}

std::string_view cephColorLabel(CephModel m) noexcept
{
    switch (m) {
    case CephModel::Chord: return "WAVE SHAPE";
    case CephModel::Fold: return "SYMMETRY BIAS";
    case CephModel::Sync: return "PULSE SHAPE";
    case CephModel::Super: return "SIDE OSC MIX";
    case CephModel::Fm2: return "HARMONIC RATIO";
    case CephModel::Pluck: return "EXCITER TONE";
    case CephModel::Formant: return "THROAT SHIFT";
    case CephModel::Ring: return "MOD SHAPE";
    default: return "COLOR";
    }
}

CephParams readCephParams(const model::Instrument& inst) noexcept
{
    namespace cp = ceph_param;
    CephParams p;
    p.volume = inst.params[cp::kVolume];
    const int rawModel = inst.params[cp::kModel];
    p.model = static_cast<CephModel>(std::clamp(rawModel, 0, kCephModelCount - 1));
    p.timbre = inst.params[cp::kTimbre];
    p.color = inst.params[cp::kColor];
    p.mod = static_cast<std::int8_t>(inst.params[cp::kMod]);
    p.modDecay = inst.params[cp::kModDecay];
    p.fineTune = static_cast<std::int8_t>(inst.params[cp::kFine]);
    p.crush = std::min<std::uint8_t>(inst.params[instrument_param::kCrush], 0x0F);
    return p;
}

void writeCephParams(model::Instrument& inst, const CephParams& p) noexcept
{
    namespace cp = ceph_param;
    inst.params[cp::kVolume] = p.volume;
    inst.params[cp::kModel] = static_cast<std::uint8_t>(std::clamp(static_cast<int>(p.model), 0, kCephModelCount - 1));
    inst.params[cp::kTimbre] = p.timbre;
    inst.params[cp::kColor] = p.color;
    inst.params[cp::kMod] = static_cast<std::uint8_t>(p.mod);
    inst.params[cp::kModDecay] = p.modDecay;
    inst.params[cp::kFine] = static_cast<std::uint8_t>(p.fineTune);
    inst.params[instrument_param::kCrush] = std::min<std::uint8_t>(p.crush, 0x0F);
}

bool cephRegionEmpty(const model::Instrument& inst) noexcept
{
    namespace cp = ceph_param;
    return inst.params[cp::kVolume] == 0 && inst.params[cp::kModel] == 0 && inst.params[cp::kTimbre] == 0 &&
           inst.params[cp::kColor] == 0 && inst.params[cp::kMod] == 0 && inst.params[cp::kModDecay] == 0 &&
           inst.params[cp::kFine] == 0;
}

} // namespace tracker::engine
