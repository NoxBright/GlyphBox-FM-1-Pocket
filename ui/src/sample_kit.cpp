#include "tracker/ui/sample_kit.hpp"

#include "tracker/engine/model/edit.hpp"
#include "tracker/engine/sample/sample_library.hpp"
#include "tracker/engine/sample/sample_params.hpp"

#include <algorithm>

namespace tracker::ui {

std::uint16_t pointAtOrBefore(std::uint32_t frame, std::uint32_t frames) noexcept
{
    if (frames == 0) {
        return 0;
    }
    const std::uint64_t p = static_cast<std::uint64_t>(std::min(frame, frames)) * 0x10000u / frames;
    return static_cast<std::uint16_t>(std::min<std::uint64_t>(p, 0xFFFE));
}

int sliceAtMarkers(ScreenContext& ctx, int instrument, int slot)
{
    using namespace engine::model;
    if (ctx.samples == nullptr || instrument < 0 || instrument >= kInstrumentCount || slot < 0 || slot >= kSampleSlots) {
        return 0;
    }
    const engine::SampleData* m = ctx.samples->get(slot);
    if (m == nullptr || m->frames == 0 || m->cues.empty()) {
        return 0;
    }
    const int n = std::min(static_cast<int>(m->cues.size()), engine::sample_param::kMaxSlices);
    Instrument inst = ctx.doc.song().instruments[static_cast<std::size_t>(instrument)];
    if (inst.type != InstrumentType::Sample) {
        return 0;
    }
    engine::SampleParams sp = engine::readSampleParams(inst);
    sp.start = pointAtOrBefore(m->cues[0], m->frames);
    sp.end = 0xFFFF;
    sp.slices = static_cast<std::uint8_t>(n >= 2 ? n : 0);
    engine::writeSampleParams(inst, sp);
    ctx.doc.edit(setInstrument(ctx.doc.song(), instrument, inst));
    if (n < 2) {
        return n; // one marker: no slices, so no slice starts to move
    }
    for (int k = 1; k < kSliceCount; ++k) {
        // 0000 means "even", so a marker on the very first point still counts as moved.
        const std::uint16_t at = k < n ? std::max<std::uint16_t>(1, pointAtOrBefore(m->cues[static_cast<std::size_t>(k)], m->frames))
                                       : std::uint16_t{0};
        ctx.doc.edit(setSliceStart(ctx.doc.song(), instrument, k, at));
    }
    return n;
}

} // namespace tracker::ui
