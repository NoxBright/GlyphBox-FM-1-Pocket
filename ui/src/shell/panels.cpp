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

void drawPadGlyph(Framebuffer& fb, int x, int y, char c, PadBits held, PadButton b)
{
    drawGlyph(fb, x, y, static_cast<std::uint8_t>(c), isHeld(held, b) ? Colour::Title : Colour::Empty);
}

void drawPadText(Framebuffer& fb, int x, int y, std::string_view s, PadBits held, PadButton b)
{
    drawText(fb, x, y, s, isHeld(held, b) ? Colour::Title : Colour::Empty);
}

// Which virtual-pad buttons are held, and the last action.
void drawPadDiagnostic(Framebuffer& fb, int x, int y, const PanelState& st)
{
    drawText(fb, x, y, "PAD", Colour::Label);
    y += 9;
    drawPadGlyph(fb, x, y, glyph::ArrowLeft, st.held, PadButton::Left);
    drawPadGlyph(fb, x + 6, y, glyph::ArrowUp, st.held, PadButton::Up);
    drawPadGlyph(fb, x + 12, y, glyph::ArrowDown, st.held, PadButton::Down);
    drawPadGlyph(fb, x + 18, y, glyph::ArrowRight, st.held, PadButton::Right);
    y += 8;
    drawPadText(fb, x, y, "L", st.held, PadButton::L);
    drawPadText(fb, x + 6, y, "R", st.held, PadButton::R);
    drawPadText(fb, x + 18, y, "B", st.held, PadButton::B);
    drawPadText(fb, x + 24, y, "A", st.held, PadButton::A);
    y += 8;
    drawPadText(fb, x, y, "SL", st.held, PadButton::Select);
    drawPadText(fb, x + 18, y, "ST", st.held, PadButton::Start);
    y += 12;
    drawText(fb, x, y, "LAST", Colour::Label);
    drawText(fb, x, y + 9, st.lastAction.empty() ? std::string_view("-") : st.lastAction, Colour::Value);
    if (!st.lastDetail.empty()) {
        drawText(fb, x, y + 18, st.lastDetail, Colour::Name);
    }
}

void drawLeftPanel(Framebuffer& fb, const PanelState& st)
{
    fb.fillRect(kLeftPanel, Colour::SidePanel);
    const int x = kLeftPanel.x + 1;
    const int w = kLeftPanel.w - 2;
    const int y = kLeftPanel.y;

    static constexpr std::array<std::int8_t, 2> kFlat{};
    const AudioView* audio = st.telemetry ? &st.telemetry->audio : nullptr;
    const bool live = audio && audio->live;
    drawScope(fb, x, y + 15, w, 11,
              live && !audio->scope.empty() ? audio->scope : std::span<const std::int8_t>(kFlat), Colour::Scope);
    drawHMeter(fb, x, y + 31, w, 3, live ? meterPixels(audio->peakLeft, w) : 0);
    drawHMeter(fb, x, y + 35, w, 3, live ? meterPixels(audio->peakRight, w) : 0);

    drawPadDiagnostic(fb, x, y + 46, st);

    const int mapW = static_cast<int>(st.map.mainRow.size()) * kGlyphW;
    drawMiniMap(fb, kLeftPanel.x + (kLeftPanel.w - mapW) / 2 + 1, kLeftPanel.bottom() - 3 * kGlyphH - 3, st.map);
}

void drawRightPanel(Framebuffer& fb, const PanelState& st)
{
    fb.fillRect(kRightPanel, Colour::SidePanel);
    const int x = kRightPanel.x + 3;
    int y = kRightPanel.y + 4;
    const bool playing = st.telemetry && st.telemetry->anyPlaying();

    // Tempo with play state: the glyph set's metronome, then PLAY while playing or STOP (M5.1).
    char tempo[8];
    std::snprintf(tempo, sizeof(tempo), "%3u", static_cast<unsigned>(st.tempo));
    drawGlyph(fb, x, y, static_cast<std::uint8_t>(glyph::Metronome), Colour::Label);
    drawGlyph(fb, x + kGlyphW, y, static_cast<std::uint8_t>(playing ? glyph::PlayIcon : glyph::Stop),
              playing ? Colour::Play : Colour::Label);
    drawText(fb, x + 2 * kGlyphW, y, tempo, Colour::Value);

    // Track note monitor: what every track is sounding, from any screen.
    y += 14;
    for (int t = 0; t < engine::model::kTrackCount; ++t) {
        const char num = static_cast<char>('1' + t);
        const std::uint8_t note =
            st.telemetry ? st.telemetry->tracks[static_cast<std::size_t>(t)].note : engine::model::kEmpty;
        const auto text = engine::model::noteText(note);
        drawText(fb, x, y + t * 9, std::string_view(&num, 1), t == st.currentTrack ? Colour::Title : Colour::Label);
        drawText(fb, x + 2 * kGlyphW, y + t * 9, text.view(),
                 note == engine::model::kEmpty ? Colour::Empty : Colour::Value);
    }

    // Audio diagnostics: CPU load, device buffer, dropouts, real-time allocations.
    y += 8 * 9 + 8;
    if (st.telemetry && st.telemetry->audio.live) {
        const AudioView& a = st.telemetry->audio;
        char line[8];
        auto stat = [&](int row, std::string_view label, unsigned value, bool bad) {
            std::snprintf(line, sizeof(line), "%3s", panelNumber(value).c_str());
            drawText(fb, x, y + row * 9, label, Colour::Label);
            drawText(fb, kRightPanel.right() - 3 * kGlyphW, y + row * 9, line, bad ? Colour::Warn : Colour::Value);
        };
        stat(0, "CPU", static_cast<unsigned>(std::max(0, a.cpuPercent)), a.cpuPercent >= 50);
        stat(1, "BUF", static_cast<unsigned>(std::max(0, a.bufferFrames)), false);
        stat(2, "XRN", a.xruns, a.xruns > 0);
        stat(3, "ALC", a.rtAllocations, a.rtAllocations > 0);
    }

    // What START is playing (M2.6): SONG, CHAIN, PHRASE or TABLE.
    if (st.telemetry && st.telemetry->mode != engine::PlayMode::Stopped) {
        std::string_view mode = "SONG";
        switch (st.telemetry->mode) {
        case engine::PlayMode::Chain: mode = "CHAIN"; break;
        case engine::PlayMode::Phrase: mode = "PHRASE"; break;
        case engine::PlayMode::Table: mode = "TABLE"; break;
        case engine::PlayMode::Live: mode = "LIVE"; break;
        default: break;
        }
        drawText(fb, x, kRightPanel.bottom() - kGlyphH - 3, mode, Colour::Play);
    }
    // MIDI clock in use: the glyph set's MIDI mark, at the right a line above the play
    // mode (PHRASE fills the panel's width).
    if (st.telemetry && (st.telemetry->sync.clockOut || st.telemetry->sync.clockIn)) {
        drawGlyph(fb, kRightPanel.right() - kGlyphW - 2, kRightPanel.bottom() - 2 * kGlyphH - 5,
                  static_cast<std::uint8_t>(glyph::Midi), st.telemetry->sync.clockIn ? Colour::Accent2 : Colour::Label);
    }
}

} // namespace

std::string panelNumber(unsigned value)
{
    if (value <= 999) {
        return std::to_string(value);
    }
    return value / 1000 <= 99 ? std::to_string(value / 1000) + "K" : std::string("99K");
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
