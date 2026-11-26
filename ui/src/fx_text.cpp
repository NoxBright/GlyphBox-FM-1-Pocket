#include "tracker/ui/fx_text.hpp"

#include "tracker/engine/model/note.hpp"

#include "tracker/ui/text.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace tracker::ui {

using namespace engine;
using namespace engine::model;

std::string paramText(const ParamInfo& p, std::uint8_t v)
{
    if (v == 0 && !p.zeroText.empty()) {
        return std::string(p.zeroText);
    }
    char b[16];
    const float x = paramValue(p, v);
    const std::string_view unit = p.unit;
    switch (p.curve) {
    case Curve::Note: return std::string(engine::model::noteText(static_cast<std::uint8_t>(x)).view());
    case Curve::Stepped: {
        const int i = static_cast<int>(x);
        if (i >= 0 && i < static_cast<int>(p.steps.size()) && !p.steps[static_cast<std::size_t>(i)].empty()) {
            return std::string(p.steps[static_cast<std::size_t>(i)]);
        }
        std::snprintf(b, sizeof(b), "%d", i);
        return b;
    }
    case Curve::Volume:
        if (x <= -119.0f) {
            return "-INF";
        }
        std::snprintf(b, sizeof(b), "%+.1fDB", static_cast<double>(x));
        return b;
    case Curve::Centered:
        if (unit.empty()) { // pan
            if (v == 0x80) {
                return "C";
            }
            std::snprintf(b, sizeof(b), "%c%d", x < 0.0f ? 'L' : 'R', static_cast<int>(std::lround(std::fabs(x))));
            return b;
        }
        break;
    default: break;
    }
    if (unit == "HZ") {
        if (x >= 10000.0f) {
            std::snprintf(b, sizeof(b), "%.0fKHZ", static_cast<double>(x) / 1000.0);
        } else if (x >= 1000.0f) {
            std::snprintf(b, sizeof(b), "%.1fKHZ", static_cast<double>(x) / 1000.0);
        } else if (x >= 10.0f) {
            std::snprintf(b, sizeof(b), "%.0fHZ", static_cast<double>(x));
        } else {
            std::snprintf(b, sizeof(b), "%.2fHZ", static_cast<double>(x));
        }
    } else if (unit == "MS") {
        std::snprintf(b, sizeof(b), x < 10.0f ? "%.1fMS" : "%.0fMS", static_cast<double>(x));
    } else if (unit == "DB") {
        std::snprintf(b, sizeof(b), "%+.1fDB", static_cast<double>(x));
    } else if (unit == "%") {
        std::snprintf(b, sizeof(b), "%.0f%%", static_cast<double>(x));
    } else if (unit == ":1") {
        std::snprintf(b, sizeof(b), "%.1f:1", static_cast<double>(x));
    } else {
        std::snprintf(b, sizeof(b), "%.2f", static_cast<double>(x));
    }
    return b;
}

const EffectInfo& slotInfo(const Rack& rack, int slot) noexcept
{
    if (slot >= kFxSlotBusA) {
        return mixerInfo(std::min(slot, kFxSlotMaster) - kFxSlotBusA);
    }
    return slot == 0 ? stripInfo() : effectInfo(rack.slots[static_cast<std::size_t>(std::clamp(slot, 1, kRackSlots) - 1)].type);
}

void drawFxDecode(Framebuffer& fb, int row, std::uint8_t address, std::uint8_t value, const Rack& rack)
{
    if (address == kEmpty) {
        drawTextAt(fb, 0, row, "FX", Colour::Label);
        drawTextAt(fb, 3, row, "-- NONE", Colour::Empty);
        return;
    }
    const int slot = fxSlot(address);
    const int param = fxParam(address);
    if (slot > kFxSlotMaster) {
        drawTextAt(fb, 0, row, "FX ADDRESS OUT OF RANGE", Colour::Warn);
        return;
    }
    const EffectInfo& info = slotInfo(rack, slot);
    char label[4] = {'S', static_cast<char>('0' + slot), '\0', '\0'};
    int col = 0;
    if (slot == 0) {
        drawTextAt(fb, 0, row, "STRIP", Colour::Accent);
        col = 6;
    } else if (slot >= kFxSlotBusA) {
        constexpr std::string_view names[3] = {"DELAY", "REVERB", "MASTER"};
        drawTextAt(fb, 0, row, names[slot - kFxSlotBusA], Colour::Accent);
        col = 7;
    } else {
        drawTextAt(fb, 0, row, label, Colour::Accent);
        drawTextAt(fb, 3, row, info.name, info.type == EffectType::None ? Colour::Empty : Colour::Name);
        col = 10;
    }
    // An empty rack slot. The mixer's (delay, reverb, master) have no effect type
    // but always have their parameters.
    if (slot > 0 && slot < kFxSlotBusA && info.type == EffectType::None) {
        drawTextAt(fb, col, row, "NO EFFECT HERE (RACK)", Colour::Empty);
        return;
    }
    if (param >= info.paramCount) {
        char unused[16];
        std::snprintf(unused, sizeof(unused), "P%X UNUSED", param);
        drawTextAt(fb, col, row, unused, Colour::Empty);
        return;
    }
    const ParamInfo& p = info.params[static_cast<std::size_t>(param)];
    drawTextAt(fb, col, row, p.name, Colour::Label);
    drawTextAt(fb, col + 10, row, paramText(p, value), Colour::Value);
}

} // namespace tracker::ui
