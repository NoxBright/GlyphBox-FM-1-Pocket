#include "tracker/ui/command_text.hpp"

#include "tracker/engine/clamp.hpp"
#include "tracker/engine/model/commands.hpp"
#include "tracker/engine/model/constants.hpp"
#include "tracker/ui/framebuffer.hpp"
#include "tracker/ui/layout.hpp"
#include "tracker/ui/text.hpp"

#include <algorithm>
#include <cstdio>

namespace tracker::ui {

using namespace engine::model;

std::string_view commandCode(std::uint8_t id) noexcept
{
    const CommandInfo* c = commandInfo(id);
    return c != nullptr ? std::string_view(c->code, 2) : std::string_view("??");
}

namespace {

// xx/16 semitone as "1.25".
std::string semitones16(int v)
{
    char b[16];
    std::snprintf(b, sizeof(b), "%d.%02d", v / 16, (v % 16) * 100 / 16);
    return b;
}

std::string percent(int v)
{
    char b[8];
    std::snprintf(b, sizeof(b), "%d%%", v * 100 / 255);
    return b;
}

} // namespace

std::string commandDetail(std::uint8_t id, std::uint8_t v)
{
    const int x = v >> 4;
    const int y = v & 0x0F;
    char b[24];
    switch (id) {
    case kCmdArpeggio:
        if (v == 0) return "STOP";
        std::snprintf(b, sizeof(b), "+%d +%d", x, y);
        return b;
    case kCmdSlideUp: return "+" + semitones16(v) + " ST/TICK";
    case kCmdSlideDown: return "-" + semitones16(v) + " ST/TICK";
    case kCmdGlide:
        if (v == 0) return "OFF: RETRIGGER";
        return semitones16(v) + " ST/TICK";
    case kCmdVibrato:
    case kCmdTremolo:
        if (y == 0) return "STOP";
        std::snprintf(b, sizeof(b), "SPEED %X DEPTH %X", x, y);
        return b;
    case kCmdFadeIn:
        std::snprintf(b, sizeof(b), "LEVEL +%02X/TICK", v);
        return b;
    case kCmdFadeOut:
        std::snprintf(b, sizeof(b), "LEVEL -%02X/TICK", v);
        return b;
    case kCmdCut:
        if (x == 0) {
            std::snprintf(b, sizeof(b), "OFF AT TICK %d", y);
        } else {
            std::snprintf(b, sizeof(b), "TO %X/F AT TICK %d", x, y);
        }
        return b;
    case kCmdDelay:
        std::snprintf(b, sizeof(b), "%d TICKS LATE", v);
        return b;
    case kCmdBeatRepeat: {
        const std::string_view slice = kRepeatSliceNames[static_cast<std::size_t>(repeatSlice(v))];
        std::snprintf(b, sizeof(b), "%.*s HEARD %dX", static_cast<int>(slice.size()), slice.data(), repeatTimes(v));
        return b;
    }
    case kCmdRetrigger:
        if (y == 0) return "OFF";
        if (x == 0) {
            std::snprintf(b, sizeof(b), "EVERY %d TICKS", y);
        } else {
            std::snprintf(b, sizeof(b), "EVERY %d, -%X/16", y, x);
        }
        return b;
    case kCmdChance: return v == 0xFF ? std::string("ALWAYS") : v == 0 ? std::string("NEVER") : percent(v);
    case kCmdKill:
        std::snprintf(b, sizeof(b), "AT TICK %d", v);
        return b;
    case kCmdOffset: return "AT " + std::to_string(v * 100 / 256) + "%";
    case kCmdHop:
        std::snprintf(b, sizeof(b), "NEXT FROM STEP %X", y);
        return b;
    case kCmdTempo:
        if (v < kMinTempo) return "BELOW 20: NONE";
        std::snprintf(b, sizeof(b), "%d BPM", v);
        return b;
    case kCmdGroove:
        if (v >= kGrooveCount) return "NO SUCH GROOVE";
        std::snprintf(b, sizeof(b), "%02X", v);
        return b;
    case kCmdTable:
        if (v >= kTableCount) return "NO TABLE"; // on a note: not even the instrument's (decision 0042)
        std::snprintf(b, sizeof(b), "RUN %02X", v);
        return b;
    case kCmdMidiCc:
        std::snprintf(b, sizeof(b), "MIDI CC VALUE %02X", v > 0x7F ? 0x7F : static_cast<int>(v));
        return b;
    case kCmdProgram:
        std::snprintf(b, sizeof(b), "PROGRAM %d", v > 0x7F ? 0x7F : static_cast<int>(v));
        return b;
    default: return "UNKNOWN COMMAND";
    }
}

std::string_view commandHelp(std::uint8_t id) noexcept
{
    switch (id) {
    case kCmdArpeggio: return "CYCLE THE NOTE, +X, +Y SEMITONES";
    case kCmdCut: return "LEVEL TO X/F AT TICK Y (X=0: OFF)";
    case kCmdSlideDown: return "SLIDE DOWN XX/16 SEMITONE A TICK";
    case kCmdGlide: return "GLIDE FROM THE LAST NOTE TO THIS";
    case kCmdFadeIn: return "LEVEL UP BY XX EVERY TICK";
    case kCmdMidiCc: return "SET THE MIDI INSTRUMENT'S CC TO XX";
    case kCmdFadeOut: return "LEVEL DOWN BY XX EVERY TICK";
    case kCmdDelay: return "HOLD THE WHOLE STEP BACK XX TICKS";
    case kCmdRetrigger: return "REPEAT EVERY Y TICKS, FADING BY X";
    case kCmdBeatRepeat: return "LOOP THE SOUND: SLICE X, Y TIMES";
    case kCmdOffset: return "START XX/256 INTO THE SAMPLE";
    case kCmdTremolo: return "WOBBLE THE LEVEL: SPEED X, DEPTH Y";
    case kCmdSlideUp: return "SLIDE UP XX/16 SEMITONE A TICK";
    case kCmdVibrato: return "WOBBLE THE PITCH: SPEED X, DEPTH Y";
    case kCmdKill: return "AT TICK XX: RELEASE, STOP EFFECTS";
    case kCmdChance: return "PLAY THE NOTE WITH CHANCE XX/FF";
    case kCmdTable: return "START TABLE XX WITH THE NOTE";
    case kCmdHop: return "END THE PHRASE, NEXT FROM STEP X";
    case kCmdGroove: return "USE GROOVE XX FROM THE NEXT STEP";
    case kCmdTempo: return "PLAY AT XX BPM (14-FF)";
    case kCmdProgram: return "MIDI: PROGRAM XX FOR THIS TRACK";
    default: return {};
    }
}

void drawCommandChooser(Framebuffer& fb, std::uint8_t current, int decodeRow)
{
    // A list beside the grid: the commands around the current one, the current one in the cursor.
    // It runs bottom to top, the way A+Up and A+Right step through it (decision 0067).
    constexpr int kCol = 23; // the box (2 px of margin each side) ends inside the centre panel
    constexpr int kTop = 3;
    constexpr int kShown = 15;
    constexpr int kWidth = 15; // "0S SAMPLE START"
    const int count = static_cast<int>(kCommands.size());
    const int at = std::max(0, commandIndex(current));
    const int first = engine::clampTo(at - kShown / 2, 0, count - kShown);
    const Rect box{layout::cellX(kCol) - 2, layout::cellY(kTop) - 2, kWidth * layout::kCellW + 4,
                           std::min(kShown, count) * layout::kCellH + 3};
    fb.fillRect(box, Colour::Panel);
    fb.rectOutline(box, Colour::Grid);
    const int shown = std::min(kShown, count);
    for (int i = 0; i < shown; ++i) {
        const CommandInfo& c = kCommands[static_cast<std::size_t>(first + i)];
        const int row = kTop + shown - 1 - i; // the first at the bottom
        if (first + i == at) {
            drawCursor(fb, kCol, row, std::string_view(c.code, 2));
            drawTextAt(fb, kCol + 3, row, c.name, Colour::Title);
        } else {
            drawTextAt(fb, kCol, row, std::string_view(c.code, 2), Colour::Text);
            drawTextAt(fb, kCol + 3, row, c.name, Colour::Label);
        }
    }
    // The decode line: what the command does.
    fb.fillRect({layout::kCentre.x, layout::cellY(decodeRow), layout::kCentre.w, layout::kCellH}, Colour::Panel);
    drawTextAt(fb, 0, decodeRow, commandCode(current), Colour::Text);
    drawTextAt(fb, 3, decodeRow, commandHelp(current), Colour::Name);
}

} // namespace tracker::ui
