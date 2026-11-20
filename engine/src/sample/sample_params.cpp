#include "tracker/engine/sample/sample_params.hpp"

#include <algorithm>
#include <cstring>

namespace tracker::engine {

namespace {

std::uint16_t read16(const model::Instrument& inst, int at) noexcept
{
    return static_cast<std::uint16_t>(inst.params[static_cast<std::size_t>(at)] |
                                      (inst.params[static_cast<std::size_t>(at) + 1] << 8));
}

void write16(model::Instrument& inst, int at, std::uint16_t v) noexcept
{
    inst.params[static_cast<std::size_t>(at)] = static_cast<std::uint8_t>(v & 0xFF);
    inst.params[static_cast<std::size_t>(at) + 1] = static_cast<std::uint8_t>(v >> 8);
}

} // namespace

SampleParams readSampleParams(const model::Instrument& inst) noexcept
{
    using namespace sample_param;
    SampleParams p;
    p.sampleSlot = inst.params[kSlot];
    p.volume = inst.params[kVolume];
    p.rootNote = inst.params[kRootNote];
    p.fineTune = static_cast<std::int8_t>(inst.params[kFineTune]);
    p.start = read16(inst, kStart);
    p.end = read16(inst, kEnd);
    p.loopStart = read16(inst, kLoopStart);
    p.loop = inst.params[kLoopMode] == 1 ? LoopMode::Forward : LoopMode::Off;
    p.resampler = inst.params[kResampler] == 1 ? Resampler::Sinc : Resampler::Cubic;
    p.reverse = inst.params[kReverse] == 1;
    p.normalise = inst.params[kNormalise] == 1;
    p.slices = std::min<std::uint8_t>(inst.params[kSlices], kMaxSlices);
    return p;
}

void writeSampleParams(model::Instrument& inst, const SampleParams& p) noexcept
{
    using namespace sample_param;
    inst.params[kSlot] = p.sampleSlot;
    inst.params[kVolume] = p.volume;
    inst.params[kRootNote] = p.rootNote;
    inst.params[kFineTune] = static_cast<std::uint8_t>(p.fineTune);
    write16(inst, kStart, p.start);
    write16(inst, kEnd, p.end);
    write16(inst, kLoopStart, p.loopStart);
    inst.params[kLoopMode] = static_cast<std::uint8_t>(p.loop);
    inst.params[kResampler] = static_cast<std::uint8_t>(p.resampler);
    inst.params[kReverse] = p.reverse ? 1 : 0;
    inst.params[kNormalise] = p.normalise ? 1 : 0;
    inst.params[kSlices] = p.slices;
}

model::Instrument makeSampleInstrument(std::uint8_t slot, std::string_view name) noexcept
{
    model::Instrument inst;
    inst.type = model::InstrumentType::Sample;
    std::memcpy(inst.name.data(), name.data(), std::min(name.size(), inst.name.size()));
    SampleParams p;
    p.sampleSlot = slot;
    writeSampleParams(inst, p);
    return inst;
}

} // namespace tracker::engine
