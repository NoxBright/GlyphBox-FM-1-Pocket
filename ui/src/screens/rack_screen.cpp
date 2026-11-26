#include "tracker/ui/screens/rack_screen.hpp"

#include "tracker/engine/clamp.hpp"
#include "tracker/engine/model/edit.hpp"
#include "tracker/engine/rack/effect_info.hpp"
#include "tracker/ui/fx_text.hpp"
#include "tracker/ui/layout.hpp"
#include "tracker/ui/screens/screen_util.hpp"
#include "tracker/ui/text.hpp"
#include "tracker/ui/widgets.hpp"

#include <algorithm>
#include <cstdio>

namespace tracker::ui {

namespace {

using namespace layout;
using namespace engine::model;
using engine::EffectInfo;
using engine::ParamInfo;
using screen_util::hexDigit;

constexpr int kFirstRow = 2;
constexpr int kNameCol = 2;
constexpr int kParamCol = 10;
constexpr int kValueCol = 20;
constexpr int kTextCol = 23;
constexpr int kLiveCol = 32;
constexpr int kDecodeRow = kRows - 1;

const RackSlot& slotOf(const Rack& rack, int slot) noexcept
{
    return slot == 0 ? rack.strip : rack.slots[static_cast<std::size_t>(slot - 1)];
}

} // namespace

void RackScreen::open(int track) noexcept
{
    track_ = std::clamp(track, 0, kTrackCount - 1);
}

// A new effect in the slot: type and every parameter at its default (one undo step).
void RackScreen::setType(ScreenContext& ctx, EffectType type)
{
    const RackSlot d = engine::defaultSlot(type);
    ctx.doc.edit(setRackEffect(ctx.doc.song(), track_, slot_, type));
    for (int i = 0; i < kRackParams; ++i) {
        ctx.doc.edit(setRackParam(ctx.doc.song(), track_, slot_, i, d.params[static_cast<std::size_t>(i)]));
    }
    if (type != EffectType::None) {
        lastType_ = type;
    }
    param_ = 0;
}

// The cursor never points past the slot's parameters. An undo or another track
// can change the slot under it, so this runs before an action as well as after.
void RackScreen::settle(const ScreenContext& ctx) noexcept
{
    const EffectInfo& now = slotInfo(ctx.doc.song().racks[static_cast<std::size_t>(track_)], slot_);
    param_ = engine::clampTo(param_, 0, now.paramCount - 1);
    if (now.paramCount == 0) {
        onParams_ = false;
    }
}

void RackScreen::handle(const Action& a, ScreenContext& ctx)
{
    settle(ctx);
    const Rack& rack = ctx.doc.song().racks[static_cast<std::size_t>(track_)];
    const EffectInfo& info = slotInfo(rack, slot_);
    switch (a.type) {
    case ActionType::Move:
        if (a.dir == Direction::Up) {
            onParams_ ? param_ = std::max(0, param_ - 1) : slot_ = std::max(0, slot_ - 1);
        } else if (a.dir == Direction::Down) {
            onParams_ ? param_ = engine::clampTo(param_ + 1, 0, info.paramCount - 1)
                      : slot_ = std::min(kRackSlots, slot_ + 1);
        } else if (a.dir == Direction::Right) {
            onParams_ = info.paramCount > 0;
        } else {
            onParams_ = false;
        }
        break;
    case ActionType::PageJump:
        if (a.dir == Direction::Up) {
            onParams_ ? param_ = 0 : slot_ = 0;
        } else if (a.dir == Direction::Down) {
            onParams_ ? param_ = std::max(0, info.paramCount - 1) : slot_ = kRackSlots;
        }
        break;
    case ActionType::PrevItem: track_ = std::max(0, track_ - 1); break;
    case ActionType::NextItem: track_ = std::min(kTrackCount - 1, track_ + 1); break;
    case ActionType::Confirm:
        if (!onParams_ && slot_ > 0 && info.type == EffectType::None) {
            setType(ctx, lastType_);
        }
        break;
    case ActionType::ValueChange: {
        const int sign = (a.dir == Direction::Right || a.dir == Direction::Up) ? 1 : -1;
        if (!onParams_) {
            if (slot_ == 0) {
                break; // the strip is always the strip
            }
            const auto at = std::find(engine::kEffectTypes.begin(), engine::kEffectTypes.end(), info.type);
            const int index = static_cast<int>(at - engine::kEffectTypes.begin());
            const int next = std::clamp(index + sign, 0, static_cast<int>(engine::kEffectTypes.size()) - 1);
            if (next != index) {
                setType(ctx, engine::kEffectTypes[static_cast<std::size_t>(next)]);
            }
        } else if (param_ < info.paramCount) {
            const bool big = a.dir == Direction::Up || a.dir == Direction::Down;
            const engine::ParamInfo& p = info.params[static_cast<std::size_t>(param_)];
            const int now = slotOf(rack, slot_).params[static_cast<std::size_t>(param_)];
            int v = now + sign * (big ? 16 : 1);
            if (!big && (p.curve == engine::Curve::Stepped || p.curve == engine::Curve::Note)) {
                // A whole step (MODE, BITS, a SOURCE, a NOTE): the first byte that shows the next value.
                const float shown = engine::paramValue(p, static_cast<std::uint8_t>(now));
                while (v > 0 && v < 0xFF && engine::paramValue(p, static_cast<std::uint8_t>(v)) == shown) {
                    v += sign;
                }
            }
            ctx.doc.edit(setRackParam(ctx.doc.song(), track_, slot_, param_, static_cast<std::uint8_t>(std::clamp(v, 0, 0xFF))));
        }
        break;
    }
    case ActionType::Cut:
        if (!onParams_) {
            if (slot_ > 0 && info.type != EffectType::None) {
                setType(ctx, EffectType::None);
            }
        } else if (param_ < info.paramCount) {
            ctx.doc.edit(setRackParam(ctx.doc.song(), track_, slot_, param_, info.params[static_cast<std::size_t>(param_)].defaultValue));
        }
        break;
    default: break;
    }
    settle(ctx);
}

void RackScreen::draw(Framebuffer& fb, const ScreenContext& ctx) const
{
    const Rack& rack = ctx.doc.song().racks[static_cast<std::size_t>(track_)];
    char text[40];
    drawTextAt(fb, 0, 0, "RACK", Colour::Title);
    drawTextAt(fb, 5, 0, "TRACK", Colour::Label);
    drawTextAt(fb, 11, 0, hexDigit(track_ + 1), Colour::Value);

    // Slot list.
    for (int s = 0; s <= kRackSlots; ++s) {
        const int r = kFirstRow + s;
        const EffectInfo& info = slotInfo(rack, s);
        drawTextAt(fb, 0, r, hexDigit(s), s == slot_ ? Colour::Text : Colour::Label);
        const bool empty = s > 0 && info.type == EffectType::None;
        drawTextAt(fb, kNameCol, r, empty ? std::string_view("------") : info.name, empty ? Colour::Empty : Colour::Name);
    }
    fb.vline(cellX(kParamCol) - 4, cellY(kFirstRow), (kRackSlots + 1) * kCellH, Colour::Grid);

    // Parameters of the selected slot.
    const EffectInfo& info = slotInfo(rack, slot_);
    // As settle() will leave them before the next input: an undo, a load or another track can
    // put a smaller effect in this slot between frames, and the cursor shows what A will edit.
    const bool onParams = onParams_ && info.paramCount > 0;
    const int param = onParams ? std::clamp(param_, 0, info.paramCount - 1) : 0;
    const RackSlot& stored = slotOf(rack, slot_);
    const auto& live = ctx.telemetry.rack.values[static_cast<std::size_t>(track_)][static_cast<std::size_t>(slot_)];
    for (int p = 0; p < info.paramCount; ++p) {
        const int r = kFirstRow + p;
        const ParamInfo& pi = info.params[static_cast<std::size_t>(p)];
        const std::uint8_t v = stored.params[static_cast<std::size_t>(p)];
        drawTextAt(fb, kParamCol, r, pi.name, onParams && p == param ? Colour::Text : Colour::Label);
        drawTextAt(fb, kValueCol, r, hex2(v).view(), v == pi.defaultValue ? Colour::Text : Colour::Value);
        drawTextAt(fb, kTextCol, r, paramText(pi, v), Colour::Name);
        const std::uint8_t lv = live[static_cast<std::size_t>(p)];
        if (ctx.telemetry.rack.valid && lv != v) {
            drawTextAt(fb, kLiveCol, r, screen_util::kPlayMarker, Colour::Play);
            drawTextAt(fb, kLiveCol + 1, r, hex2(lv).view(), Colour::Play);
        }
    }
    if (slot_ > 0 && info.type == EffectType::None) {
        drawTextAt(fb, kParamCol, kFirstRow, "EMPTY SLOT", Colour::Empty);
        drawTextAt(fb, kParamCol, kFirstRow + 1, "A: ADD AN EFFECT", Colour::Empty);
    }

    // Cursor.
    if (onParams) {
        drawCursor(fb, kValueCol, kFirstRow + param, hex2(stored.params[static_cast<std::size_t>(param)]).view());
    } else {
        const bool empty = slot_ > 0 && info.type == EffectType::None;
        drawCursor(fb, kNameCol, kFirstRow + slot_, empty ? std::string_view("------") : info.name);
    }

    // Decode line.
    fb.hline(kCentre.x, cellY(kDecodeRow) - 2, kCentre.w, Colour::Grid);
    if (onParams) {
        const ParamInfo& pi = info.params[static_cast<std::size_t>(param)];
        const std::string lo = paramText(pi, 0x00);
        const std::string hi = paramText(pi, 0xFF);
        std::snprintf(text, sizeof(text), "FX %X%X: %s TO %s", slot_, param, lo.c_str(), hi.c_str());
        drawTextAt(fb, 0, kDecodeRow, text, Colour::Text);
    } else if (slot_ == 0) {
        drawTextAt(fb, 0, kDecodeRow, "CHANNEL STRIP: AFTER THE EFFECTS", Colour::Label);
    } else if (info.type == EffectType::None) {
        drawTextAt(fb, 0, kDecodeRow, "A: ADD   A+LEFT/RIGHT: CHOOSE", Colour::Label);
    } else {
        std::snprintf(text, sizeof(text), "SLOT %d  A+LEFT/RIGHT: TYPE  B+A: EMPTY", slot_);
        drawTextAt(fb, 0, kDecodeRow, text, Colour::Label);
    }
}

} // namespace tracker::ui
