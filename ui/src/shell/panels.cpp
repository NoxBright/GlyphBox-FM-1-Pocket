#include "tracker/ui/shell/panels.hpp"

#include "tracker/engine/model/note.hpp"
#include "tracker/ui/font.hpp"
#include "tracker/ui/layout.hpp"
#include "tracker/ui/text.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <span>

namespace tracker::ui {

namespace {

using namespace layout;

// A glyph or a string at a cell of the screen grid.
void glyphAt(Framebuffer& fb, int col, int row, char c, Colour fg)
{
    drawGlyph(fb, gridX(col), gridY(row), static_cast<std::uint8_t>(c), fg);
}

void textAt(Framebuffer& fb, int col, int row, std::string_view s, Colour fg)
{
    drawText(fb, gridX(col), gridY(row), s, fg);
}

Colour heldColour(PadBits held, PadButton b)
{
    return isHeld(held, b) ? Colour::Title : Colour::Empty;
}

// Left panel: the master output, then what is playing.
void drawLeftPanel(Framebuffer& fb, const PanelState& st)
{
    fb.fillRect(kLeftPanel, Colour::SidePanel);
    constexpr int c = kLeftCol;
    constexpr int w = kPanelCols * kCellW;

    // Rows 0-3: the oscilloscope. Row 4: the stereo meter, left above right.
    static constexpr std::array<std::int8_t, 2> kFlat{};
    const AudioView* audio = st.telemetry ? &st.telemetry->audio : nullptr;
    const bool live = audio && audio->live;
    drawScope(fb, gridX(c), gridY(2), w, 11,
              live && !audio->scope.empty() ? audio->scope : std::span<const std::int8_t>(kFlat), Colour::Scope);
    drawHMeter(fb, gridX(c), gridY(4), w, 3, live ? meterPixels(audio->peakLeft, w) : 0);
    drawHMeter(fb, gridX(c), gridY(4) + 4, w, 3, live ? meterPixels(audio->peakRight, w) : 0);

    // Row 6: tempo with play state, the glyph set's metronome, then PLAY while playing or STOP (M5.1).
    const bool playing = st.telemetry && st.telemetry->anyPlaying();
    char tempo[8];
    std::snprintf(tempo, sizeof(tempo), "%3u", static_cast<unsigned>(st.tempo));
    glyphAt(fb, c, 6, glyph::Metronome, Colour::Label);
    glyphAt(fb, c + 1, 6, playing ? glyph::PlayIcon : glyph::Stop, playing ? Colour::Play : Colour::Label);
    textAt(fb, c + 2, 6, tempo, Colour::Value);

    // Rows 8-15: the track note monitor, what every track is sounding, from any screen.
    for (int t = 0; t < engine::model::kTrackCount; ++t) {
        const char num = static_cast<char>('1' + t);
        const std::uint8_t note =
            st.telemetry ? st.telemetry->tracks[static_cast<std::size_t>(t)].note : engine::model::kEmpty;
        const auto text = engine::model::noteText(note);
        textAt(fb, c, 8 + t, std::string_view(&num, 1), t == st.currentTrack ? Colour::Title : Colour::Label);
        textAt(fb, c + 2, 8 + t, text.view(), note == engine::model::kEmpty ? Colour::Empty : Colour::Value);
    }

    // Rows 17-20: audio diagnostics, CPU load, device buffer, dropouts, real-time allocations.
    if (st.telemetry && st.telemetry->audio.live) {
        const AudioView& a = st.telemetry->audio;
        char line[8];
        auto stat = [&](int row, std::string_view label, unsigned value, bool bad) {
            std::snprintf(line, sizeof(line), "%3s", panelNumber(value).data());
            textAt(fb, c, row, label, Colour::Label);
            textAt(fb, c + kPanelCols - 3, row, line, bad ? Colour::Warn : Colour::Value);
        };
        stat(17, "CPU", static_cast<unsigned>(std::max(0, a.cpuPercent)), a.cpuPercent >= 50);
        stat(18, "BUF", static_cast<unsigned>(std::max(0, a.bufferFrames)), false);
        stat(19, "XRN", a.xruns, a.xruns > 0);
        stat(20, "ALC", a.rtAllocations, a.rtAllocations > 0);
    }

    // Row 23, last cell: MIDI clock in use, the glyph set's MIDI mark (a row above the
    // play mode, since PHRASE fills most of the panel's width).
    if (st.telemetry && (st.telemetry->sync.clockOut || st.telemetry->sync.clockIn)) {
        glyphAt(fb, c + kPanelCols - 1, 23, glyph::Midi, st.telemetry->sync.clockIn ? Colour::Accent2 : Colour::Label);
    }
    // Row 24: what START is playing (M2.6): SONG, CHAIN, PHRASE, TABLE or LIVE.
    if (st.telemetry && st.telemetry->mode != engine::PlayMode::Stopped) {
        std::string_view mode = "SONG";
        switch (st.telemetry->mode) {
        case engine::PlayMode::Chain: mode = "CHAIN"; break;
        case engine::PlayMode::Phrase: mode = "PHRASE"; break;
        case engine::PlayMode::Table: mode = "TABLE"; break;
        case engine::PlayMode::Live: mode = "LIVE"; break;
        default: break;
        }
        textAt(fb, c, 24, mode, Colour::Play);
    }
}

// Right panel: which pad buttons are held, the last action, and the mini-map.
void drawRightPanel(Framebuffer& fb, const PanelState& st)
{
    fb.fillRect(kRightPanel, Colour::SidePanel);
    constexpr int c = kRightCol;

    // Rows 0-3: the pad.
    textAt(fb, c, 0, "PAD", Colour::Label);
    glyphAt(fb, c, 1, glyph::ArrowLeft, heldColour(st.held, PadButton::Left));
    glyphAt(fb, c + 1, 1, glyph::ArrowUp, heldColour(st.held, PadButton::Up));
    glyphAt(fb, c + 2, 1, glyph::ArrowDown, heldColour(st.held, PadButton::Down));
    glyphAt(fb, c + 3, 1, glyph::ArrowRight, heldColour(st.held, PadButton::Right));
    textAt(fb, c, 2, "L", heldColour(st.held, PadButton::L));
    textAt(fb, c + 1, 2, "R", heldColour(st.held, PadButton::R));
    textAt(fb, c + 3, 2, "B", heldColour(st.held, PadButton::B));
    textAt(fb, c + 4, 2, "A", heldColour(st.held, PadButton::A));
    textAt(fb, c, 3, "SL", heldColour(st.held, PadButton::Select));
    textAt(fb, c + 3, 3, "ST", heldColour(st.held, PadButton::Start));

    // Rows 5-7: the last action, and what an undo or redo changed.
    textAt(fb, c, 5, "LAST", Colour::Label);
    textAt(fb, c, 6, st.lastAction.empty() ? std::string_view("-") : st.lastAction, Colour::Value);
    if (!st.lastDetail.empty()) {
        textAt(fb, c, 7, st.lastDetail, Colour::Name);
    }

    // Rows 22-24: the mini-map (above, main row, below), centred on whole cells.
    drawMiniMap(fb, gridX(c + (kPanelCols - MiniMap::kCols) / 2), gridY(22), st.map);
}

} // namespace

std::array<char, 4> panelNumber(unsigned value) noexcept
{
    std::array<char, 4> out{};
    if (value <= 999) {
        std::snprintf(out.data(), out.size(), "%u", value);
    } else if (value / 1000 <= 99) {
        std::snprintf(out.data(), out.size(), "%uK", value / 1000);
    } else {
        std::snprintf(out.data(), out.size(), "99K");
    }
    return out;
}

void drawFrame(Framebuffer& fb, const PanelState& state) noexcept
{
    fb.clear(Colour::Void);
    fb.fillRect(kTopBezel, Colour::Bezel);
    fb.fillRect(kBottomBezel, Colour::Bezel);
    drawLeftPanel(fb, state);
    drawRightPanel(fb, state);
    fb.fillRect(kCentre, Colour::Panel);
}

} // namespace tracker::ui
