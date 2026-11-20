#include "tracker/ui/command_text.hpp"

#include "tracker/engine/model/commands.hpp"
#include "tracker/engine/model/constants.hpp"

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
        if (v >= kTableCount) return "NO SUCH TABLE";
        std::snprintf(b, sizeof(b), "RUN %02X", v);
        return b;
    case kCmdMidiCc:
        std::snprintf(b, sizeof(b), "MIDI CC VALUE %02X", v > 0x7F ? 0x7F : static_cast<int>(v));
        return b;
    default: return "UNKNOWN COMMAND";
    }
}

} // namespace tracker::ui
