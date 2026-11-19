// Static mock screens (M0.4/M0.5) with fake data. They show the real font,
// layout, colour roles and widgets, and respond to the cursor, before any
// model exists. Replaced by real views in M1.

#include "tracker/ui/font.hpp"
#include "tracker/ui/layout.hpp"
#include "tracker/ui/test_screen.hpp"
#include "tracker/ui/text.hpp"
#include "tracker/ui/widgets.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdint>
#include <cstdio>
#include <span>
#include <string_view>

namespace tracker::ui {

namespace {

using namespace layout;

constexpr std::string_view kPlay{&glyph::Play, 1};
constexpr char kHexDigits[] = "0123456789ABCDEF";

bool isEmpty(std::string_view s) noexcept { return s.empty() || s[0] == '-'; }
Colour cellColour(std::string_view s) noexcept { return isEmpty(s) ? Colour::Empty : Colour::Value; }

std::uint8_t parseHex(std::string_view s) noexcept
{
    unsigned v = 0;
    std::from_chars(s.data(), s.data() + s.size(), v, 16);
    return static_cast<std::uint8_t>(v);
}

// Screen map letters (DESIGN.md §3.3): Song Chain Phrase Instrument Table.
constexpr std::string_view kMainRow = "SCPIT";

// ---------------------------------------------------------------------------
// Side panels (DESIGN.md §2.3)
// Left:  oscilloscope, stereo output meter, pad diagnostic, mini-map.
// Right: tempo + play state, 8-track note monitor, position.
// ---------------------------------------------------------------------------

struct PanelState {
    MiniMap map;
    int currentTrack = 0;                  // 0-7
    std::array<std::string_view, 8> notes; // what each track is playing
    const MockView* view = nullptr;
};

// Fixed mock waveform (78 sin 2t + 34 sin(5t + 0.6) + 12 sin 11t, truncated).
// Stored as constants rather than computed, so golden screenshots cannot
// differ between platforms' maths libraries.
const std::array<std::int8_t, 64>& scopeSamples()
{
    static constexpr std::array<std::int8_t, 64> samples = {
        19,  55,  73,  71,  62,  58,  61,  61,  53,  40,  36,  47,  66,  77,  68,  43,
        16,  -5,  -23, -47, -79, -106, -115, -101, -75, -54, -45, -41, -32, -18, -7,  -8,
        -19, -25, -14, 14,  47,  71,  83,  91,  102, 112, 107, 81,  43,  9,   -8,  -12,
        -16, -25, -36, -38, -31, -23, -29, -51, -80, -98, -98, -88, -77, -68, -52, -22,
    };
    return samples;
}

void drawPadGlyph(Framebuffer& fb, int x, int y, char c, PadBits held, PadButton b)
{
    drawGlyph(fb, x, y, static_cast<std::uint8_t>(c), isHeld(held, b) ? Colour::Title : Colour::Empty);
}

void drawPadText(Framebuffer& fb, int x, int y, std::string_view s, PadBits held, PadButton b)
{
    drawText(fb, x, y, s, isHeld(held, b) ? Colour::Title : Colour::Empty);
}

// Which virtual-pad buttons are held, and the last action: lets you check a
// controller mapping and the grammar at a glance.
void drawPadDiagnostic(Framebuffer& fb, int x, int y, const MockView& v)
{
    drawText(fb, x, y, "PAD", Colour::Label);
    y += 9;
    drawPadGlyph(fb, x, y, glyph::ArrowLeft, v.held, PadButton::Left);
    drawPadGlyph(fb, x + 6, y, glyph::ArrowUp, v.held, PadButton::Up);
    drawPadGlyph(fb, x + 12, y, glyph::ArrowDown, v.held, PadButton::Down);
    drawPadGlyph(fb, x + 18, y, glyph::ArrowRight, v.held, PadButton::Right);
    y += 8;
    drawPadText(fb, x, y, "L", v.held, PadButton::L);
    drawPadText(fb, x + 6, y, "R", v.held, PadButton::R);
    drawPadText(fb, x + 18, y, "B", v.held, PadButton::B);
    drawPadText(fb, x + 24, y, "A", v.held, PadButton::A);
    y += 8;
    drawPadText(fb, x, y, "SL", v.held, PadButton::Select);
    drawPadText(fb, x + 18, y, "ST", v.held, PadButton::Start);
    y += 12;
    drawText(fb, x, y, "LAST", Colour::Label);
    drawText(fb, x, y + 9, v.lastAction.empty() ? std::string_view("-") : v.lastAction, Colour::Value);
}

void drawLeftPanel(Framebuffer& fb, const PanelState& st)
{
    fb.fillRect(kLeftPanel, Colour::SidePanel);
    const int x = kLeftPanel.x + 1;
    const int w = kLeftPanel.w - 2;
    const int y = kLeftPanel.y;

    const AudioView* audio = st.view ? st.view->audio : nullptr;
    if (audio && audio->live) {
        static constexpr std::array<std::int8_t, 2> kFlat{};
        drawScope(fb, x, y + 15, w, 11, audio->scope.empty() ? std::span<const std::int8_t>(kFlat) : audio->scope,
                  Colour::Scope);
        drawHMeter(fb, x, y + 31, w, 3, meterPixels(audio->peakLeft, w));
        drawHMeter(fb, x, y + 35, w, 3, meterPixels(audio->peakRight, w));
    } else {
        drawScope(fb, x, y + 15, w, 11, scopeSamples(), Colour::Scope);
        drawHMeter(fb, x, y + 31, w, 3, 27);
        drawHMeter(fb, x, y + 35, w, 3, 36);
    }

    if (st.view) {
        drawPadDiagnostic(fb, x, y + 46, *st.view);
    }

    const int mapW = static_cast<int>(st.map.mainRow.size()) * kGlyphW;
    drawMiniMap(fb, kLeftPanel.x + (kLeftPanel.w - mapW) / 2 + 1, kLeftPanel.bottom() - 3 * kGlyphH - 3, st.map);
}

void drawRightPanel(Framebuffer& fb, const PanelState& st)
{
    fb.fillRect(kRightPanel, Colour::SidePanel);
    const int x = kRightPanel.x + 3;
    int y = kRightPanel.y + 4;
    const bool playing = st.view == nullptr || st.view->playing;

    // Tempo with play state: T▶128 while playing, T■128 when stopped.
    drawText(fb, x, y, "T", Colour::Label);
    drawGlyph(fb, x + kGlyphW, y, static_cast<std::uint8_t>(playing ? glyph::Play : glyph::Block),
              playing ? Colour::Play : Colour::Label);
    drawText(fb, x + 2 * kGlyphW, y, "128", Colour::Value);

    // Track note monitor: what every track is playing, from any screen.
    y += 14;
    for (int t = 0; t < 8; ++t) {
        const char num = static_cast<char>('1' + t);
        const std::string_view note = playing ? st.notes[static_cast<std::size_t>(t)] : std::string_view("---");
        drawText(fb, x, y + t * 9, std::string_view(&num, 1), t == st.currentTrack ? Colour::Title : Colour::Label);
        drawText(fb, x + 2 * kGlyphW, y + t * 9, note, cellColour(note));
    }

    y += 8 * 9 + 8;
    const AudioView* audio = st.view ? st.view->audio : nullptr;
    if (audio && audio->live) {
        // Audio diagnostics (M0.6): CPU load, device buffer, dropouts, real-time allocations.
        char line[8];
        auto stat = [&](int row, std::string_view label, unsigned value, bool bad) {
            std::snprintf(line, sizeof(line), "%3u", value);
            drawText(fb, x, y + row * 9, label, Colour::Label);
            // Value right-aligned to the panel edge, leaving a gap after the label.
            drawText(fb, kRightPanel.right() - 3 * kGlyphW, y + row * 9, line, bad ? Colour::Warn : Colour::Value);
        };
        stat(0, "CPU", static_cast<unsigned>(std::min(audio->cpuPercent, 999)), audio->cpuPercent >= 50);
        stat(1, "BUF", static_cast<unsigned>(std::min(audio->bufferFrames, 999)), false);
        stat(2, "XRN", static_cast<unsigned>(std::min<std::uint32_t>(audio->xruns, 999)), audio->xruns > 0);
        stat(3, "ALC", static_cast<unsigned>(std::min<std::uint32_t>(audio->rtAllocations, 999)),
             audio->rtAllocations > 0);
    } else {
        drawText(fb, x, y, "POS", Colour::Label);
        drawText(fb, x, y + 9, "00:12", Colour::Text);
    }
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

constexpr int kDecodeRow = kRows - 1;

// ---------------------------------------------------------------------------
// Phrase screen (DESIGN.md §4.1)
// ---------------------------------------------------------------------------

namespace phrase {

constexpr int kColStep = 0;
constexpr int kColMarker = 1;
constexpr int kFirstStepRow = 3;
constexpr int kPlayStep = 8;

// Cursor columns: note, instrument, volume, FX, CMD.
constexpr int kFieldCol[kPhraseColumns] = {2, 6, 9, 12, 17};

struct Step {
    std::array<std::string_view, kPhraseColumns> f; // note, inst, vol, fx, cmd
};

constexpr std::array<Step, 16> kSteps = {{
    {{"C-3", "01", "C0", "----", "----"}},
    {{"---", "--", "--", "----", "----"}},
    {{"C-3", "01", "80", "----", "0C02"}},
    {{"---", "--", "--", "----", "----"}},
    {{"D#3", "01", "C0", "1240", "----"}},
    {{"---", "--", "--", "----", "----"}},
    {{"G-3", "01", "A0", "----", "0A37"}},
    {{"---", "--", "--", "125E", "----"}},
    {{"C-4", "01", "FF", "0280", "----"}},
    {{"---", "--", "--", "----", "----"}},
    {{"A#3", "01", "C0", "----", "0U04"}},
    {{"---", "--", "--", "----", "----"}},
    {{"G-3", "01", "A0", "1270", "----"}},
    {{"---", "--", "--", "----", "0V48"}},
    {{"OFF", "--", "--", "----", "----"}},
    {{"---", "--", "--", "0200", "----"}},
}};

void drawFx(Framebuffer& fb, int row, std::string_view fx)
{
    if (isEmpty(fx)) {
        drawTextAt(fb, kFieldCol[3], row, fx, Colour::Empty);
        return;
    }
    // Address half and value half in different colours (DESIGN.md §4.2).
    drawTextAt(fb, kFieldCol[3], row, fx.substr(0, 2), Colour::Accent);
    drawTextAt(fb, kFieldCol[3] + 2, row, fx.substr(2, 2), Colour::Accent2);
}

// Mock decode line for the cell under the cursor.
void drawDecode(Framebuffer& fb, int col, std::string_view cell)
{
    const int r = kDecodeRow;
    if (isEmpty(cell)) {
        drawTextAt(fb, 0, r, "EMPTY", Colour::Label);
        return;
    }
    switch (col) {
    case 0:
        drawTextAt(fb, 0, r, cell == "OFF" ? "NOTE OFF" : "NOTE", Colour::Label);
        if (cell != "OFF") {
            drawTextAt(fb, 5, r, cell, Colour::Value);
        }
        break;
    case 1:
        drawTextAt(fb, 0, r, "INSTR", Colour::Label);
        drawTextAt(fb, 6, r, cell, Colour::Value);
        drawTextAt(fb, 9, r, "SAMPLE", Colour::Name);
        drawTextAt(fb, 16, r, "BASS.WAV", Colour::Value);
        break;
    case 2:
        drawParam(fb, 0, r, "VOLUME", 7, parseHex(cell), 10);
        break;
    case 3: {
        // slot . param . value
        constexpr std::string_view strip[] = {"VOLUME", "PAN", "SEND A", "SEND B"};
        constexpr std::string_view filter[] = {"MODE", "DRIVE", "CUTOFF", "RES"};
        const int slot = cell[0] - '0';
        const int param = cell[1] - '0';
        const std::uint8_t value = parseHex(cell.substr(2, 2));
        if (slot == 0) {
            drawTextAt(fb, 0, r, "STRIP", Colour::Accent);
            drawParam(fb, 6, r, strip[param & 3], 7, value, 10);
        } else {
            const char s[2] = {'S', cell[0]};
            drawTextAt(fb, 0, r, std::string_view(s, 2), Colour::Accent);
            drawTextAt(fb, 3, r, "FILTER", Colour::Name);
            drawParam(fb, 10, r, filter[param & 3], 7, value, 10);
        }
        break;
    }
    case 4: {
        const std::string_view code = cell.substr(0, 2);
        const std::string_view val = cell.substr(2, 2);
        if (code == "0A") {
            const char s[9] = {'+', val[0], ' ', '+', val[1]};
            drawTextAt(fb, 0, r, "0A ARPEGGIO", Colour::Name);
            drawTextAt(fb, 12, r, std::string_view(s, 5), Colour::Value);
        } else if (code == "0C") {
            drawTextAt(fb, 0, r, "0C CUT AFTER", Colour::Name);
            drawTextAt(fb, 13, r, val, Colour::Value);
            drawTextAt(fb, 16, r, "TICKS", Colour::Label);
        } else if (code == "0U") {
            drawTextAt(fb, 0, r, "0U SLIDE UP", Colour::Name);
            drawTextAt(fb, 12, r, val, Colour::Value);
        } else if (code == "0V") {
            drawTextAt(fb, 0, r, "0V VIBRATO", Colour::Name);
            drawTextAt(fb, 11, r, "SPEED", Colour::Label);
            drawTextAt(fb, 17, r, val.substr(0, 1), Colour::Value);
            drawTextAt(fb, 19, r, "DEPTH", Colour::Label);
            drawTextAt(fb, 25, r, val.substr(1, 1), Colour::Value);
        }
        break;
    }
    default:
        break;
    }
}

void draw(Framebuffer& fb, const MockView& v)
{
    const int curRow = std::clamp(v.cursorRow, 0, kMockRows - 1);
    const int curCol = std::clamp(v.cursorCol, 0, kPhraseColumns - 1);

    PanelState st;
    st.map = {kMainRow, 2, 'F', 'R'};
    st.currentTrack = 0;
    st.notes = {"C-4", "G-3", "---", "D#5", "---", "---", "A-2", "---"};
    st.view = &v;
    drawFrame(fb, st);

    drawTextAt(fb, 0, 0, "PHRASE", Colour::Title);
    drawTextAt(fb, 7, 0, "0F", Colour::Value);
    drawTextAt(fb, 32, 0, "TRACK 1", Colour::Label);

    constexpr std::string_view labels[kPhraseColumns] = {"NOT", "IN", "VL", "FX", "CMD"};
    for (int c = 0; c < kPhraseColumns; ++c) {
        drawTextAt(fb, kFieldCol[c], 2, labels[c], c == curCol ? Colour::Text : Colour::Label);
    }

    for (int i = 0; i < kMockRows; ++i) {
        const int row = kFirstStepRow + i;
        const Step& s = kSteps[static_cast<std::size_t>(i)];
        const bool playing = v.playing && i == kPlayStep;
        const Colour stepColour = playing ? Colour::Play : (i % 4 == 0 ? Colour::Text : Colour::Label);
        drawTextAt(fb, kColStep, row, std::string_view(&kHexDigits[i], 1), stepColour);
        if (playing) {
            drawTextAt(fb, kColMarker, row, kPlay, Colour::Play);
        }
        for (int c = 0; c < kPhraseColumns; ++c) {
            if (c == 3) {
                drawFx(fb, row, s.f[3]);
            } else {
                drawTextAt(fb, kFieldCol[c], row, s.f[static_cast<std::size_t>(c)],
                           cellColour(s.f[static_cast<std::size_t>(c)]));
            }
        }
    }

    const std::string_view cell = kSteps[static_cast<std::size_t>(curRow)].f[static_cast<std::size_t>(curCol)];
    drawCursor(fb, kFieldCol[curCol], kFirstStepRow + curRow, cell);

    drawTextAt(fb, 0, 20, "INS", Colour::Label);
    drawTextAt(fb, 4, 20, "01", Colour::Value);
    drawTextAt(fb, 7, 20, "SAMPLE", Colour::Name);
    drawTextAt(fb, 14, 20, "BASS.WAV", Colour::Value);
    drawParam(fb, 0, 21, "VOL", 4, 0xC0, 8);
    drawParam(fb, 20, 21, "PAN", 4, 0x80, 8);
    drawParam(fb, 0, 22, "CUT", 4, 0x5E, 8);
    drawParam(fb, 20, 22, "RES", 4, 0x00, 8);

    drawDecodeSeparator(fb);
    drawDecode(fb, curCol, cell);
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
constexpr int kSelFirstRow = 10, kSelLastRow = 11, kSelFirstTrack = 3, kSelLastTrack = 4;

std::string_view chainAt(int row, int track)
{
    return kSongRows[static_cast<std::size_t>(row)].substr(static_cast<std::size_t>(track) * 3, 2);
}

void draw(Framebuffer& fb, const MockView& v)
{
    const int curRow = std::clamp(v.cursorRow, 0, kMockRows - 1);
    const int curTrack = std::clamp(v.cursorCol, 0, kSongTracks - 1);

    PanelState st;
    st.map = {kMainRow, 0, 0, 0};
    st.currentTrack = curTrack;
    st.notes = {"C-4", "G-3", "E-3", "D#5", "---", "C-2", "A-2", "---"};
    st.view = &v;
    drawFrame(fb, st);

    drawTextAt(fb, 0, 0, "SONG", Colour::Title);
    drawTextAt(fb, 30, 0, "DEMO TUNE", Colour::Label);

    for (int t = 0; t < kSongTracks; ++t) {
        const char num = static_cast<char>('1' + t);
        drawTextAt(fb, chainCol(t), 2, std::string_view(&num, 1), t == curTrack ? Colour::Title : Colour::Label);
    }

    for (int r = kSelFirstRow; r <= kSelLastRow; ++r) {
        const int x0 = cellX(chainCol(kSelFirstTrack)) - 1;
        const int x1 = cellX(chainCol(kSelLastTrack) + 2);
        fb.fillRect({x0, cellY(kFirstRow + r), x1 - x0, kCellH}, Colour::Selection);
    }

    for (int r = 0; r < kMockRows; ++r) {
        const int row = kFirstRow + r;
        drawTextAt(fb, 0, row, hex2(static_cast<std::uint8_t>(r)).view(), r % 4 == 0 ? Colour::Text : Colour::Label);
        for (int t = 0; t < kSongTracks; ++t) {
            const std::string_view chain = chainAt(r, t);
            if (v.playing && kPlayRow[t] == r) {
                drawTextAt(fb, markerCol(t), row, kPlay, Colour::Play);
            }
            drawTextAt(fb, chainCol(t), row, chain, cellColour(chain));
        }
    }

    const std::string_view chain = chainAt(curRow, curTrack);
    drawCursor(fb, chainCol(curTrack), kFirstRow + curRow, chain);

    drawDecodeSeparator(fb);
    if (isEmpty(chain)) {
        drawTextAt(fb, 0, kDecodeRow, "EMPTY", Colour::Label);
    } else {
        drawTextAt(fb, 0, kDecodeRow, "CHAIN", Colour::Label);
        drawTextAt(fb, 6, kDecodeRow, chain, Colour::Value);
        drawTextAt(fb, 9, kDecodeRow, "TRACK", Colour::Label);
        const char num = static_cast<char>('1' + curTrack);
        drawTextAt(fb, 15, kDecodeRow, std::string_view(&num, 1), Colour::Value);
        drawTextAt(fb, 17, kDecodeRow, "ROW", Colour::Label);
        drawTextAt(fb, 21, kDecodeRow, hex2(static_cast<std::uint8_t>(curRow)).view(), Colour::Value);
    }
}

} // namespace song

} // namespace

void drawMockPhraseScreen(Framebuffer& fb, const MockView& view) noexcept { phrase::draw(fb, view); }

void drawMockPhraseScreen(Framebuffer& fb) noexcept
{
    MockView v;
    v.cursorRow = 4;
    v.cursorCol = 3;
    phrase::draw(fb, v);
}

void drawMockSongScreen(Framebuffer& fb, const MockView& view) noexcept { song::draw(fb, view); }

void drawMockSongScreen(Framebuffer& fb) noexcept
{
    MockView v;
    v.cursorRow = 5;
    v.cursorCol = 2;
    song::draw(fb, v);
}

void drawMockPlaceholderScreen(Framebuffer& fb, std::string_view title, int mapIndex, const MockView& view) noexcept
{
    constexpr char above[5] = {0, 'P', 'F', 0, 0};
    constexpr char below[5] = {0, 'G', 'R', 'W', 0};
    const int m = std::clamp(mapIndex, 0, 4);

    PanelState st;
    st.map = {kMainRow, m, above[m], below[m]};
    st.currentTrack = 0;
    st.notes = {"C-4", "G-3", "---", "D#5", "---", "---", "A-2", "---"};
    st.view = &view;
    drawFrame(fb, st);

    drawTextAt(fb, 0, 0, title, Colour::Title);
    drawTextAt(fb, 0, 3, "THIS SCREEN ARRIVES IN M1", Colour::Label);
    drawTextAt(fb, 0, 5, "SELECT+LEFT/RIGHT: OTHER SCREENS", Colour::Empty);
}

} // namespace tracker::ui
