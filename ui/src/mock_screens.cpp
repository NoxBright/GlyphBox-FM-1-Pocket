// Static mock screens (M0.4) with fake data. They show the real font, layout,
// colour roles and widgets before any model exists. Replaced by real views in M1.

#include "tracker/ui/font.hpp"
#include "tracker/ui/layout.hpp"
#include "tracker/ui/test_screen.hpp"
#include "tracker/ui/text.hpp"
#include "tracker/ui/widgets.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <string_view>

namespace tracker::ui {

namespace {

using namespace layout;

constexpr std::string_view kPlay{&glyph::Play, 1};

bool isEmpty(std::string_view s) noexcept { return s.empty() || s[0] == '-'; }
Colour cellColour(std::string_view s) noexcept { return isEmpty(s) ? Colour::Empty : Colour::Value; }

// ---------------------------------------------------------------------------
// Side panels (DESIGN.md §2.3)
// Left:  oscilloscope, stereo output meter, mini-map.
// Right: tempo, 8-track note monitor, position.
// ---------------------------------------------------------------------------

struct PanelState {
    MiniMap map;
    int currentTrack = 0;                  // 0-7
    std::array<std::string_view, 8> notes; // what each track is playing
};

const std::array<std::int8_t, 64>& scopeSamples()
{
    static const auto samples = [] {
        std::array<std::int8_t, 64> s{};
        for (std::size_t i = 0; i < s.size(); ++i) {
            const double t = static_cast<double>(i) / static_cast<double>(s.size()) * 6.283185307179586;
            const double v = 78.0 * std::sin(2.0 * t) + 34.0 * std::sin(5.0 * t + 0.6) + 12.0 * std::sin(11.0 * t);
            s[i] = static_cast<std::int8_t>(v);
        }
        return s;
    }();
    return samples;
}

void drawLeftPanel(Framebuffer& fb, const PanelState& st)
{
    fb.fillRect(kLeftPanel, Colour::SidePanel);
    const int x = kLeftPanel.x + 1;
    const int w = kLeftPanel.w - 2;
    const int y = kLeftPanel.y;

    // Oscilloscope.
    drawScope(fb, x, y + 15, w, 11, scopeSamples(), Colour::Scope);

    // Stereo output meter.
    drawHMeter(fb, x, y + 31, w, 3, 27);
    drawHMeter(fb, x, y + 35, w, 3, 36);

    // Mini-map, centred, at the bottom.
    const int mapW = static_cast<int>(st.map.mainRow.size()) * kGlyphW;
    drawMiniMap(fb, kLeftPanel.x + (kLeftPanel.w - mapW) / 2 + 1, kLeftPanel.bottom() - 3 * kGlyphH - 3, st.map);
}

void drawRightPanel(Framebuffer& fb, const PanelState& st)
{
    fb.fillRect(kRightPanel, Colour::SidePanel);
    const int x = kRightPanel.x + 3;
    int y = kRightPanel.y + 4;

    // Tempo: T▶128
    drawText(fb, x, y, "T", Colour::Label);
    drawGlyph(fb, x + kGlyphW, y, static_cast<std::uint8_t>(glyph::Play), Colour::Label);
    drawText(fb, x + 2 * kGlyphW, y, "128", Colour::Value);

    // Track note monitor: what every track is playing, from any screen.
    y += 14;
    for (int t = 0; t < 8; ++t) {
        const char num = static_cast<char>('1' + t);
        const std::string_view note = st.notes[static_cast<std::size_t>(t)];
        drawText(fb, x, y + t * 9, std::string_view(&num, 1), t == st.currentTrack ? Colour::Title : Colour::Label);
        drawText(fb, x + 2 * kGlyphW, y + t * 9, note, cellColour(note));
    }

    // Song position.
    y += 8 * 9 + 8;
    drawText(fb, x, y, "POS", Colour::Label);
    drawText(fb, x, y + 9, "00:12", Colour::Text);
}

void drawFrame(Framebuffer& fb, const PanelState& st)
{
    fb.clear(Colour::Void);
    fb.fillRect(kTopBezel, Colour::Bezel);
    fb.fillRect(kBottomBezel, Colour::Bezel);
    drawLeftPanel(fb, st);
    drawRightPanel(fb, st);
    fb.fillRect(kCentre, Colour::Panel);
}

void drawDecodeSeparator(Framebuffer& fb) { fb.hline(kCentre.x, cellY(kRows - 1) - 2, kCentre.w, Colour::Grid); }

// Screen map letters (DESIGN.md §3.3): main row Song Chain Phrase Instrument Table.
constexpr std::string_view kMainRow = "SCPIT";

// ---------------------------------------------------------------------------
// Phrase screen (DESIGN.md §4.1)
//   row 0      title            row 2      column labels
//   rows 3-18  16 steps         rows 20-22 instrument context
//   row 24     decode line
// Step row: S▶NOT IN VL FX   CMD   (single hex step digit, inline play marker)
// ---------------------------------------------------------------------------

namespace phrase {

constexpr int kColStep = 0;
constexpr int kColMarker = 1;
constexpr int kColNote = 2;
constexpr int kColInst = 6;
constexpr int kColVol = 9;
constexpr int kColFx = 12;
constexpr int kColCmd = 17;
constexpr int kFirstStepRow = 3;

struct Step {
    std::string_view note, inst, vol, fx, cmd;
};

constexpr std::array<Step, 16> kSteps = {{
    {"C-3", "01", "C0", "----", "----"},
    {"---", "--", "--", "----", "----"},
    {"C-3", "01", "80", "----", "0C02"},
    {"---", "--", "--", "----", "----"},
    {"D#3", "01", "C0", "1240", "----"},
    {"---", "--", "--", "----", "----"},
    {"G-3", "01", "A0", "----", "0A37"},
    {"---", "--", "--", "125E", "----"},
    {"C-4", "01", "FF", "0280", "----"},
    {"---", "--", "--", "----", "----"},
    {"A#3", "01", "C0", "----", "0U04"},
    {"---", "--", "--", "----", "----"},
    {"G-3", "01", "A0", "1270", "----"},
    {"---", "--", "--", "----", "0V48"},
    {"OFF", "--", "--", "----", "----"},
    {"---", "--", "--", "0200", "----"},
}};

constexpr int kCursorStep = 4;
constexpr int kPlayStep = 8;

void drawFx(Framebuffer& fb, int row, std::string_view fx)
{
    if (isEmpty(fx)) {
        drawTextAt(fb, kColFx, row, fx, Colour::Empty);
        return;
    }
    // Address half and value half in different colours (DESIGN.md §4.2).
    drawTextAt(fb, kColFx, row, fx.substr(0, 2), Colour::Accent);
    drawTextAt(fb, kColFx + 2, row, fx.substr(2, 2), Colour::Accent2);
}

void draw(Framebuffer& fb)
{
    PanelState st;
    st.map = {kMainRow, 2, 'F', 'R'};
    st.currentTrack = 0;
    st.notes = {"C-4", "G-3", "---", "D#5", "---", "---", "A-2", "---"};
    drawFrame(fb, st);

    drawTextAt(fb, 0, 0, "PHRASE", Colour::Title);
    drawTextAt(fb, 7, 0, "0F", Colour::Value);
    drawTextAt(fb, 32, 0, "TRACK 1", Colour::Label);

    drawTextAt(fb, kColNote, 2, "NOT", Colour::Label);
    drawTextAt(fb, kColInst, 2, "IN", Colour::Label);
    drawTextAt(fb, kColVol, 2, "VL", Colour::Label);
    drawTextAt(fb, kColFx, 2, "FX", Colour::Label);
    drawTextAt(fb, kColCmd, 2, "CMD", Colour::Label);

    constexpr char kHexDigits[] = "0123456789ABCDEF";
    for (int i = 0; i < 16; ++i) {
        const int row = kFirstStepRow + i;
        const Step& s = kSteps[static_cast<std::size_t>(i)];
        const bool playing = i == kPlayStep;
        const Colour stepColour = playing ? Colour::Play : (i % 4 == 0 ? Colour::Text : Colour::Label);
        drawTextAt(fb, kColStep, row, std::string_view(&kHexDigits[i], 1), stepColour);
        if (playing) {
            drawTextAt(fb, kColMarker, row, kPlay, Colour::Play);
        }
        drawTextAt(fb, kColNote, row, s.note, cellColour(s.note));
        drawTextAt(fb, kColInst, row, s.inst, cellColour(s.inst));
        drawTextAt(fb, kColVol, row, s.vol, cellColour(s.vol));
        drawFx(fb, row, s.fx);
        drawTextAt(fb, kColCmd, row, s.cmd, cellColour(s.cmd));
    }

    drawCursor(fb, kColFx, kFirstStepRow + kCursorStep, kSteps[kCursorStep].fx);

    // Instrument context with value bars.
    drawTextAt(fb, 0, 20, "INS", Colour::Label);
    drawTextAt(fb, 4, 20, "01", Colour::Value);
    drawTextAt(fb, 7, 20, "SAMPLE", Colour::Name);
    drawTextAt(fb, 14, 20, "BASS.WAV", Colour::Value);
    drawParam(fb, 0, 21, "VOL", 4, 0xC0, 8);
    drawParam(fb, 20, 21, "PAN", 4, 0x80, 8);
    drawParam(fb, 0, 22, "CUT", 4, 0x5E, 8);
    drawParam(fb, 20, 22, "RES", 4, 0x00, 8);

    // Decode line for the cell under the cursor (DESIGN.md §4.2).
    drawDecodeSeparator(fb);
    drawTextAt(fb, 0, kRows - 1, "S1", Colour::Accent);
    drawTextAt(fb, 3, kRows - 1, "FILTER", Colour::Name);
    drawTextAt(fb, 10, kRows - 1, "CUTOFF", Colour::Label);
    drawTextAt(fb, 17, kRows - 1, "= 1.2KHZ", Colour::Value);
}

} // namespace phrase

// ---------------------------------------------------------------------------
// Song screen: 16 rows x 8 tracks of chain numbers. Tracks play independently,
// so every track has its own play marker in front of its current chain.
// Track t: marker at column 3 + 4t, chain at columns 4 + 4t and 5 + 4t.
// ---------------------------------------------------------------------------

namespace song {

constexpr int kFirstRow = 3;
constexpr int markerCol(int t) { return 3 + 4 * t; }
constexpr int chainCol(int t) { return 4 + 4 * t; }

constexpr std::array<std::string_view, 16> kSongRows = {{
    "00 10 20 30 -- -- -- --",
    "00 11 20 31 40 -- -- --",
    "01 10 21 30 40 50 -- --",
    "01 11 21 31 41 50 60 --",
    "02 12 22 32 42 51 60 70",
    "02 12 22 33 42 51 61 70",
    "03 13 23 32 43 52 61 71",
    "03 13 23 33 43 52 62 71",
    "00 10 20 30 40 50 62 72",
    "00 11 20 31 40 50 63 72",
    "04 14 24 34 44 53 63 73",
    "04 14 24 34 44 53 -- 73",
    "-- -- -- -- -- -- -- --",
    "-- -- -- -- -- -- -- --",
    "-- -- -- -- -- -- -- --",
    "-- -- -- -- -- -- -- --",
}};

constexpr int kPlayRow[8] = {8, 8, 8, 8, 8, 9, 6, 8};
constexpr int kCursorRow = 5;
constexpr int kCursorTrack = 2;
constexpr int kSelFirstRow = 10, kSelLastRow = 11, kSelFirstTrack = 3, kSelLastTrack = 4;

std::string_view chainAt(int row, int track)
{
    return kSongRows[static_cast<std::size_t>(row)].substr(static_cast<std::size_t>(track) * 3, 2);
}

void draw(Framebuffer& fb)
{
    PanelState st;
    st.map = {kMainRow, 0, 0, 0};
    st.currentTrack = kCursorTrack;
    st.notes = {"C-4", "G-3", "E-3", "D#5", "---", "C-2", "A-2", "---"};
    drawFrame(fb, st);

    drawTextAt(fb, 0, 0, "SONG", Colour::Title);
    drawTextAt(fb, 27, 0, "DEMO TUNE", Colour::Label);

    for (int t = 0; t < 8; ++t) {
        const char num = static_cast<char>('1' + t);
        drawTextAt(fb, chainCol(t), 2, std::string_view(&num, 1),
                   t == kCursorTrack ? Colour::Title : Colour::Label);
    }

    // Selection block (copy/paste) behind its cells.
    for (int r = kSelFirstRow; r <= kSelLastRow; ++r) {
        const int x0 = cellX(chainCol(kSelFirstTrack)) - 1;
        const int x1 = cellX(chainCol(kSelLastTrack) + 2);
        fb.fillRect({x0, cellY(kFirstRow + r), x1 - x0, kCellH}, Colour::Selection);
    }

    for (int r = 0; r < 16; ++r) {
        const int row = kFirstRow + r;
        drawTextAt(fb, 0, row, hex2(static_cast<std::uint8_t>(r)).view(), r % 4 == 0 ? Colour::Text : Colour::Label);
        for (int t = 0; t < 8; ++t) {
            const std::string_view chain = chainAt(r, t);
            if (kPlayRow[t] == r) {
                drawTextAt(fb, markerCol(t), row, kPlay, Colour::Play);
            }
            drawTextAt(fb, chainCol(t), row, chain, cellColour(chain));
        }
    }

    drawCursor(fb, chainCol(kCursorTrack), kFirstRow + kCursorRow, chainAt(kCursorRow, kCursorTrack));

    drawDecodeSeparator(fb);
    drawTextAt(fb, 0, layout::kRows - 1, "CHAIN", Colour::Label);
    drawTextAt(fb, 6, layout::kRows - 1, "22", Colour::Value);
    drawTextAt(fb, 9, layout::kRows - 1, "PHRASES", Colour::Label);
    drawTextAt(fb, 17, layout::kRows - 1, "20 21 22 23", Colour::Value);
}

} // namespace song

} // namespace

void drawMockPhraseScreen(Framebuffer& fb) noexcept { phrase::draw(fb); }

void drawMockSongScreen(Framebuffer& fb) noexcept { song::draw(fb); }

} // namespace tracker::ui
