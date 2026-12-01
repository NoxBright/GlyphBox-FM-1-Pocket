// GlyphBox Pocket's screens (fm1/ui, P2): what the controls do to the song, and each screen as a golden image
// (tests/golden/fm1/*.png, 240 x 240). To accept an intended change: set TRACKER_UPDATE_GOLDENS=1, run the
// fm1_pocket test, then review the changed PNGs before committing.

#include "../../fm1/core/pocket.h"
#include "../../fm1/ui/pk_ui.h"

#include "../../assets/fonts/torrent_6x7.h"

#include <doctest.h>

#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION
#if defined(_MSC_VER)
#pragma warning(push, 0)
#elif defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#endif
#include <stb_image.h>
#include <stb_image_write.h>
#if defined(_MSC_VER)
#pragma warning(pop)
#elif defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

namespace {

namespace fs = std::filesystem;

struct Rig {
    std::unique_ptr<PkSong> song = std::make_unique<PkSong>();
    PkSeq seq{};
    PkUi ui{};
    Rig()
    {
        pk_song_demo(song.get());
        pk_seq_init(&seq, 44100);
        pk_ui_init(&ui, kTorrentGlyphs, 0);
    }
    PkUiOut press(int button)
    {
        PkInput in{};
        in.pressed = 1u << button;
        in.key_down = in.key_up = -1;
        return pk_ui_input(&ui, song.get(), &seq, &in);
    }
    PkUiOut turn(int knob, int detents)
    {
        PkInput in{};
        in.enc[knob] = static_cast<std::int8_t>(detents);
        in.key_down = in.key_up = -1;
        return pk_ui_input(&ui, song.get(), &seq, &in);
    }
    PkUiOut key(int k, bool down)
    {
        PkInput in{};
        in.key_down = static_cast<std::int8_t>(down ? k : -1);
        in.key_up = static_cast<std::int8_t>(down ? -1 : k);
        return pk_ui_input(&ui, song.get(), &seq, &in);
    }
    // The whole screen, as the FM-1 draws it line by line.
    std::vector<std::uint16_t> screen() const
    {
        std::vector<std::uint16_t> px(PK_UI_W * PK_UI_H);
        for (int line = 0; line < PK_UI_LINES; ++line) {
            pk_ui_draw_line(&ui, song.get(), &seq, line, px.data() + pk_ui_line_y(line) * PK_UI_W);
        }
        return px;
    }
};

bool updating()
{
    constexpr const char* kVar = "TRACKER_UPDATE_GOLDENS";
    std::string value;
#if defined(_MSC_VER)
    char* v = nullptr;
    std::size_t n = 0;
    if (_dupenv_s(&v, &n, kVar) == 0 && v != nullptr) {
        value = v;
        std::free(v);
    }
#else
    if (const char* v = std::getenv(kVar)) {
        value = v;
    }
#endif
    return !value.empty() && value != "0";
}

std::vector<std::uint8_t> toRgb(const std::vector<std::uint16_t>& px)
{
    std::vector<std::uint8_t> rgb(px.size() * 3);
    for (std::size_t i = 0; i < px.size(); ++i) {
        const unsigned c = px[i];
        const unsigned r = (c >> 11) & 31u, g = (c >> 5) & 63u, b = c & 31u;
        rgb[3 * i] = static_cast<std::uint8_t>(r << 3 | r >> 2);
        rgb[3 * i + 1] = static_cast<std::uint8_t>(g << 2 | g >> 4);
        rgb[3 * i + 2] = static_cast<std::uint8_t>(b << 3 | b >> 2);
    }
    return rgb;
}

void checkGolden(const char* name, const std::vector<std::uint16_t>& px)
{
    const fs::path golden = fs::path(TRACKER_GOLDEN_DIR) / "fm1" / (std::string(name) + ".png");
    const std::vector<std::uint8_t> rgb = toRgb(px);
    if (updating()) {
        fs::create_directories(golden.parent_path());
        REQUIRE(stbi_write_png(golden.string().c_str(), PK_UI_W, PK_UI_H, 3, rgb.data(), PK_UI_W * 3) != 0);
        MESSAGE("updated ", golden.string());
        return;
    }
    int w = 0, h = 0, comp = 0;
    stbi_uc* expected = stbi_load(golden.string().c_str(), &w, &h, &comp, 3);
    if (expected == nullptr) {
        const fs::path actual = fs::path(TRACKER_GOLDEN_OUT) / "fm1" / (std::string(name) + ".actual.png");
        fs::create_directories(actual.parent_path());
        stbi_write_png(actual.string().c_str(), PK_UI_W, PK_UI_H, 3, rgb.data(), PK_UI_W * 3);
        FAIL_CHECK("no reference image ", golden.string(), "; wrote ", actual.string(),
                   ". Review it, then set TRACKER_UPDATE_GOLDENS=1 to accept.");
        return;
    }
    REQUIRE(w == PK_UI_W);
    REQUIRE(h == PK_UI_H);
    long diffs = 0;
    for (std::size_t i = 0; i < rgb.size(); ++i) {
        diffs += expected[i] != rgb[i] ? 1 : 0;
    }
    stbi_image_free(expected);
    if (diffs != 0) {
        const fs::path actual = fs::path(TRACKER_GOLDEN_OUT) / "fm1" / (std::string(name) + ".actual.png");
        fs::create_directories(actual.parent_path());
        stbi_write_png(actual.string().c_str(), PK_UI_W, PK_UI_H, 3, rgb.data(), PK_UI_W * 3);
    }
    CHECK_MESSAGE(diffs == 0, name, ": ", diffs, " channel values differ; see the .actual.png in ", TRACKER_GOLDEN_OUT);
}

void play(Rig& r, const PkUiOut& out, std::uint32_t frames)
{
    if (out.play == PK_DO_SONG) {
        pk_seq_play(&r.seq, r.song.get(), out.id);
    } else if (out.play == PK_DO_CHAIN) {
        pk_seq_play_chain(&r.seq, r.song.get(), out.track, out.id);
    } else if (out.play == PK_DO_PHRASE) {
        pk_seq_play_phrase(&r.seq, r.song.get(), out.track, out.id);
    }
    std::vector<PkEvent> ev(256);
    for (std::uint32_t at = 0; at < frames; at += 256) {
        pk_seq_advance(&r.seq, r.song.get(), 256, ev.data(), 256);
    }
}

} // namespace

TEST_CASE("pocket ui: SEL goes into a song cell's chain, its phrase, its instrument; HOME comes back out")
{
    Rig r;
    CHECK(r.ui.screen == PK_SCR_SONG);
    r.turn(PK_E_COL, 1); // track 2: the bass
    r.press(PK_B_SEL);
    CHECK(r.ui.screen == PK_SCR_CHAIN);
    CHECK(r.ui.chain == 1);
    CHECK(r.ui.track == 1);
    r.press(PK_B_SEL);
    CHECK(r.ui.screen == PK_SCR_PHRASE);
    CHECK(r.ui.phrase == 1);
    r.press(PK_B_SEL);
    CHECK(r.ui.screen == PK_SCR_INSTRUMENT);
    CHECK(r.ui.instrument == 1); // the bass's own, on its first step
    r.press(PK_B_HOME);
    r.press(PK_B_HOME);
    r.press(PK_B_HOME);
    CHECK(r.ui.screen == PK_SCR_SONG);
    r.press(PK_B_GLO);
    CHECK(r.ui.screen == PK_SCR_PROJECT);
    r.press(PK_B_GLO);
    CHECK(r.ui.screen == PK_SCR_SONG);
}

TEST_CASE("pocket ui: SEL on an empty cell makes a new chain, on an empty chain step a new phrase")
{
    Rig r;
    r.turn(PK_E_COL, 5); // track 6, empty
    const PkUiOut a = r.press(PK_B_SEL);
    CHECK(a.edited);
    CHECK(r.song->rows[0][5] == 4); // chains 0-3 are the demo's
    CHECK(r.ui.chain == 4);
    const PkUiOut b = r.press(PK_B_SEL);
    CHECK(b.edited);
    CHECK(r.song->chains[4].steps[0].phrase == 4); // phrases 0-3 are the demo's
    CHECK(r.ui.screen == PK_SCR_PHRASE);
}

TEST_CASE("pocket ui: the note keys write notes on PHRASE, with the instrument on an empty step, and move down")
{
    Rig r;
    r.turn(PK_E_COL, 5);
    r.press(PK_B_SEL);
    r.press(PK_B_SEL); // phrase 04, empty
    r.ui.last_instrument = 2;
    const PkUiOut o = r.key(7, true); // F-3 + 7 = C-4
    CHECK(o.note == 48);
    CHECK(o.instrument == 2);
    CHECK(r.song->phrases[4].steps[0].note == 48);
    CHECK(r.song->phrases[4].steps[0].instrument == 2);
    CHECK(r.ui.phrase_row == 1);
    CHECK(r.key(7, false).release == 1);
    r.press(PK_B_OCTUP);
    CHECK(r.key(0, true).note == 4 * 12 + 5); // F-4
    // PRESET a semitone, K1 an octave; EDIT writes OFF; REC clears
    r.turn(PK_E_ROW, -1);
    r.turn(PK_E_VALUE, 2);
    CHECK(r.song->phrases[4].steps[1].note == 4 * 12 + 7);
    r.turn(PK_E_BIG, -1);
    CHECK(r.song->phrases[4].steps[1].note == 3 * 12 + 7);
    r.press(PK_B_EDIT);
    CHECK(r.song->phrases[4].steps[1].note == PK_NOTE_OFF);
    r.press(PK_B_REC);
    CHECK(r.song->phrases[4].steps[1].note == PK_NOTE_EMPTY);
    // the volume column: an empty one takes C0 first
    r.turn(PK_E_COL, 2);
    r.turn(PK_E_VALUE, 1);
    CHECK((r.song->phrases[4].steps[1].flags & PK_HAS_VOLUME) != 0);
    CHECK(r.song->phrases[4].steps[1].volume == 0xC0);
}

TEST_CASE("pocket ui: ARP copies the row, SEQ pastes it; PLAY plays what is on screen, or stops")
{
    Rig r;
    r.press(PK_B_SEL);
    r.press(PK_B_SEL); // phrase 00, the lead
    r.press(PK_B_ARP);
    r.turn(PK_E_ROW, 1);
    CHECK(r.press(PK_B_SEQ).edited);
    CHECK(r.song->phrases[0].steps[1].note == r.song->phrases[0].steps[0].note);
    PkUiOut o = r.press(PK_B_PLAY);
    CHECK(o.play == PK_DO_PHRASE);
    CHECK(o.id == 0);
    play(r, o, 100);
    CHECK(r.press(PK_B_PLAY).play == PK_DO_STOP);
    r.press(PK_B_HOME);
    pk_seq_stop(&r.seq);
    play(r, PkUiOut{}, 256);
    o = r.press(PK_B_PLAY);
    CHECK(o.play == PK_DO_CHAIN);
    r.press(PK_B_HOME);
    o = r.press(PK_B_PLAY);
    CHECK(o.play == PK_DO_SONG);
    CHECK(o.id == 0);
}

TEST_CASE("pocket ui: the instrument screen's fields follow its type; PROJECT sets the tempo")
{
    Rig r;
    r.ui.screen = PK_SCR_INSTRUMENT;
    r.ui.instrument = 2; // the hat, NOISE
    r.turn(PK_E_ROW, 2); // MODE
    r.turn(PK_E_VALUE, 3); // SHORT + 3
    CHECK(r.song->instruments[2].shape == PK_NOISE_BROWN);
    r.turn(PK_E_ROW, -2);
    r.turn(PK_E_VALUE, -1); // TYPE: WAVE
    CHECK(r.song->instruments[2].type == PK_WAVE);
    CHECK(r.song->instruments[2].name[0] == 'H'); // the name stays
    r.ui.screen = PK_SCR_PROJECT;
    r.turn(PK_E_BIG, 2);
    CHECK(r.song->tempo == 160);
}

TEST_CASE("pocket ui: every screen matches its golden image")
{
    {
        Rig r;
        r.turn(PK_E_ROW, 2);
        r.turn(PK_E_COL, 3);
        checkGolden("song", r.screen());
        PkUiOut o{};
        o.play = PK_DO_SONG;
        r.turn(PK_E_ROW, -2);
        play(r, o, 4725 * 5 + 10); // the sixth step of every part
        checkGolden("song_playing", r.screen());
    }
    {
        Rig r;
        r.press(PK_B_SEL);
        r.turn(PK_E_ROW, 1);
        r.turn(PK_E_COL, 1);
        checkGolden("chain", r.screen());
    }
    {
        Rig r;
        r.press(PK_B_SEL);
        r.press(PK_B_SEL);
        r.turn(PK_E_ROW, 4);
        PkUiOut o{};
        o.play = PK_DO_PHRASE;
        play(r, o, 4725 * 6 + 10);
        checkGolden("phrase_playing", r.screen());
    }
    {
        Rig r;
        r.press(PK_B_SEL);
        r.press(PK_B_SEL);
        r.press(PK_B_SEL);
        r.turn(PK_E_ROW, 3);
        checkGolden("instrument", r.screen());
    }
    {
        Rig r;
        r.press(PK_B_GLO);
        checkGolden("project", r.screen());
        r.press(PK_B_ARP);
        checkGolden("project_message", r.screen()); // "NOTHING TO COPY" in the header
    }
}
