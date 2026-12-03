// GlyphBox Pocket's screens (fm1/ui): what the controls do to the song, and each screen as a golden image
// (tests/golden/fm1/*.png, 240 x 240). To accept an intended change: set POCKET_UPDATE_GOLDENS=1, run the
// fm1_pocket test, then review the changed PNGs before committing.

#include "../../fm1/core/pocket.h"
#include "../../fm1/ui/pk_ui.h"

#include "../../fm1/app/assets/torrent_6x7.h"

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
#include <cstring>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace {

namespace fs = std::filesystem;

const std::int16_t* tables()
{
    static const std::vector<std::int16_t> t = [] {
        std::vector<std::int16_t> v(PK_WAVES_LEN);
        pk_waves_build(v.data());
        return v;
    }();
    return t.data();
}

struct Rig {
    std::unique_ptr<PkSong> song = std::make_unique<PkSong>();
    PkSeq seq{};
    PkUi ui{};
    Rig()
    {
        pk_song_demo(song.get());
        pk_seq_init(&seq, 44100);
        pk_ui_init(&ui, kTorrentGlyphs, tables(), 0);
    }
    PkUiOut press(int button)
    {
        PkInput in{};
        in.pressed = 1u << button;
        in.key_down = -1;
        return pk_ui_input(&ui, song.get(), &seq, &in);
    }
    PkUiOut turn(int knob, int detents)
    {
        PkInput in{};
        in.enc[knob] = static_cast<std::int8_t>(detents);
        in.key_down = -1;
        return pk_ui_input(&ui, song.get(), &seq, &in);
    }
    PkUiOut key(int k, bool down)
    {
        PkInput in{};
        in.key_down = static_cast<std::int8_t>(down ? k : -1);
        in.keys_up = down ? 0u : 1u << k;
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
    void play(const PkUiOut& out, std::uint32_t frames)
    {
        if (out.play == PK_DO_SONG) {
            pk_seq_play(&seq, song.get(), out.id);
        } else if (out.play == PK_DO_PHRASE) {
            pk_seq_play_phrase(&seq, song.get(), out.track, out.id);
        }
        std::vector<PkEvent> ev(256);
        for (std::uint32_t at = 0; at < frames; at += 256) {
            pk_seq_advance(&seq, song.get(), 256, ev.data(), 256);
        }
    }
};

bool updating()
{
    constexpr const char* kVar = "POCKET_UPDATE_GOLDENS";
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

void writePng(const fs::path& p, const std::vector<std::uint8_t>& rgb)
{
    fs::create_directories(p.parent_path());
    stbi_write_png(p.string().c_str(), PK_UI_W, PK_UI_H, 3, rgb.data(), PK_UI_W * 3);
}

void checkGolden(const char* name, const std::vector<std::uint16_t>& px)
{
    const fs::path golden = fs::path(POCKET_GOLDEN_DIR) / "fm1" / (std::string(name) + ".png");
    const fs::path actual = fs::path(POCKET_GOLDEN_OUT) / "fm1" / (std::string(name) + ".actual.png");
    const std::vector<std::uint8_t> rgb = toRgb(px);
    if (updating()) {
        writePng(golden, rgb);
        MESSAGE("updated ", golden.string());
        return;
    }
    int w = 0, h = 0, comp = 0;
    stbi_uc* expected = stbi_load(golden.string().c_str(), &w, &h, &comp, 3);
    if (expected == nullptr) {
        writePng(actual, rgb);
        FAIL_CHECK("no reference image ", golden.string(), "; wrote ", actual.string(),
                   ". Review it, then set POCKET_UPDATE_GOLDENS=1 to accept.");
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
        writePng(actual, rgb);
    }
    CHECK_MESSAGE(diffs == 0, name, ": ", diffs, " channel values differ; see the .actual.png in ", POCKET_GOLDEN_OUT);
}

} // namespace

TEST_CASE("pocket ui: the SELECT knob turns through SONG, PHRASE, INSTRUMENT and DETAIL; pages go back; HOME is SONG")
{
    Rig r;
    CHECK(r.ui.screen == PK_SCR_SONG);
    r.turn(PK_E_TAB, 1);
    CHECK(r.ui.screen == PK_SCR_PHRASE);
    r.turn(PK_E_TAB, 1);
    CHECK(r.ui.screen == PK_SCR_INSTRUMENT);
    r.turn(PK_E_TAB, 1);
    CHECK(r.ui.screen == PK_SCR_DETAIL);
    r.turn(PK_E_TAB, 1);
    CHECK(r.ui.screen == PK_SCR_SONG);
    r.turn(PK_E_TAB, -2);
    CHECK(r.ui.screen == PK_SCR_INSTRUMENT);
    r.press(PK_B_SEQ);
    CHECK(r.ui.screen == PK_PG_MIXER);
    r.press(PK_B_SEQ); // pressed again: back to the tab
    CHECK(r.ui.screen == PK_SCR_INSTRUMENT);
    r.press(PK_B_ARP);
    CHECK(r.ui.screen == PK_PG_HELP);
    r.turn(PK_E_TAB, 1); // from a page: back to the tab it came from
    CHECK(r.ui.screen == PK_SCR_INSTRUMENT);
    for (int b : {PK_B_FX, PK_B_ENV, PK_B_LFO, PK_B_EDIT, PK_B_GLO}) {
        r.press(b);
        CHECK(r.ui.screen >= PK_TABS);
    }
    CHECK(r.ui.screen == PK_PG_PROJECT);
    r.press(PK_B_HOME);
    CHECK(r.ui.screen == PK_SCR_SONG);
}

TEST_CASE("pocket ui: SEL opens a song cell's phrase (an empty cell gets a new one) and a step's instrument")
{
    Rig r;
    r.turn(PK_E_COL, 1); // the bass
    r.press(PK_B_SEL);
    CHECK(r.ui.screen == PK_SCR_PHRASE);
    CHECK(r.ui.phrase == 1);
    CHECK(r.ui.track == 1);
    r.press(PK_B_SEL);
    CHECK(r.ui.screen == PK_SCR_INSTRUMENT);
    CHECK(r.ui.instrument == 1);
    r.press(PK_B_HOME);
    r.turn(PK_E_COL, 4); // track 6, empty
    const PkUiOut o = r.press(PK_B_SEL);
    CHECK(o.edited);
    CHECK(r.song->rows[0][5] == 7); // phrases 0-6 are the demo's
    CHECK(r.ui.phrase == 7);
    // K1 on SONG picks the cell's phrase, K2 by 16
    r.press(PK_B_HOME);
    r.turn(PK_E_ROW, 3);
    r.turn(PK_E_K1, 1);
    CHECK(r.song->rows[3][5] == 7); // an empty cell takes the last one used
    r.turn(PK_E_K2, 1);
    CHECK(r.song->rows[3][5] == 23);
    r.press(PK_B_REC);
    CHECK(r.song->rows[3][5] == PK_EMPTY);
}

TEST_CASE("pocket ui: on PHRASE K1 is the field under the cursor, K2 the volume, K3 the command, K4 its value")
{
    Rig r;
    r.turn(PK_E_COL, 5);
    r.press(PK_B_SEL); // phrase 07, empty, on track 6
    r.ui.last_instrument = 2;
    const PkUiOut o = r.key(7, true); // F-3 + 7 = C-4
    CHECK(o.note == 48);
    CHECK(o.instrument == 2);
    const PkPhrase& ph = r.song->phrases[7];
    CHECK(ph.steps[0].note == 48);
    CHECK(ph.steps[0].instrument == 2);
    CHECK(r.ui.phrase_row == 1);
    CHECK(r.key(7, false).release == 1);
    r.turn(PK_E_ROW, -1);
    r.turn(PK_E_K1, 3); // the note under the cursor, a semitone a click
    CHECK(ph.steps[0].note == 51);
    CHECK(r.ui.phrase_row == 0);
    r.turn(PK_E_COL, 1); // ALGO: to the instrument
    r.turn(PK_E_K1, 1);
    CHECK(ph.steps[0].note == 51);
    CHECK(ph.steps[0].instrument == 3);
    r.turn(PK_E_K2, 1); // K2: the volume; an empty one takes C0 first
    CHECK((ph.steps[0].flags & PK_HAS_VOLUME) != 0);
    CHECK(ph.steps[0].volume == 0xC0);
    r.turn(PK_E_K2, -3); // a quick turn: eight a detent
    CHECK(ph.steps[0].volume == 0xC0 - 24);
    r.turn(PK_E_K3, 1); // K3: the command
    CHECK(ph.steps[0].cmd == PK_CMD_ARPEGGIO);
    r.turn(PK_E_K4, 1); // K4: its value
    CHECK(ph.steps[0].cmd_value == 1);
    r.turn(PK_E_K3, 10);
    CHECK(ph.steps[0].cmd == PK_CMD_VIBRATO);
    // below 00: the instrument and the volume empty again; the command turned to its first: none
    r.turn(PK_E_K1, -1);
    r.turn(PK_E_K1, -1);
    r.turn(PK_E_K1, -1);
    r.turn(PK_E_K1, -1);
    CHECK(ph.steps[0].instrument == PK_EMPTY);
    for (int i = 0; i < 7; ++i) { // A8 down 24 a turn: 00 after seven
        r.turn(PK_E_K2, -3);
    }
    CHECK((ph.steps[0].flags & PK_HAS_VOLUME) != 0);
    CHECK(ph.steps[0].volume == 0);
    r.turn(PK_E_K2, -1); // below 00: empty
    CHECK((ph.steps[0].flags & PK_HAS_VOLUME) == 0);
    r.turn(PK_E_K3, -20);
    CHECK(ph.steps[0].cmd == PK_CMD_NONE);
    CHECK(ph.steps[0].cmd_value == 0);
    // K1 on the last three columns: the same as K2, K3 and K4
    r.turn(PK_E_COL, 1);
    r.turn(PK_E_K1, 1); // (empty: the volume used last)
    r.turn(PK_E_K1, 1);
    CHECK((ph.steps[0].flags & PK_HAS_VOLUME) != 0);
    CHECK(ph.steps[0].volume == 1);
    r.turn(PK_E_COL, 1);
    r.turn(PK_E_K1, 1);
    CHECK(ph.steps[0].cmd == PK_CMD_ARPEGGIO);
    r.turn(PK_E_COL, 9); // (the last column, and no further)
    r.turn(PK_E_K1, 1);
    CHECK(ph.steps[0].cmd_value == 1);
    CHECK(ph.steps[0].volume == 1);
    CHECK(ph.steps[0].note == 51);
    // REC clears the field under the cursor; on an empty note it writes OFF
    r.press(PK_B_REC);
    CHECK(ph.steps[0].cmd == PK_CMD_NONE);
    r.turn(PK_E_COL, -2);
    r.press(PK_B_REC);
    CHECK((ph.steps[0].flags & PK_HAS_VOLUME) == 0);
    CHECK(ph.steps[0].note == 51);
    r.turn(PK_E_COL, -2);
    r.press(PK_B_REC);
    CHECK(ph.steps[0].note == PK_NOTE_EMPTY);
    r.press(PK_B_REC);
    CHECK(ph.steps[0].note == PK_NOTE_OFF);
    // OCT+ raises the keyboard
    r.press(PK_B_OCTUP);
    CHECK(r.key(0, true).note == 4 * 12 + 5);
}

TEST_CASE("pocket ui: on INSTRUMENT, K1 changes the field; the filter's and the pitch's rows have four, K1-K4")
{
    Rig r;
    r.turn(PK_E_TAB, 2);
    REQUIRE(r.ui.screen == PK_SCR_INSTRUMENT);
    PkInstrument& lead = r.song->instruments[0];
    r.turn(PK_E_ROW, 1); // TYPE | VOL
    r.turn(PK_E_COL, 1);
    r.turn(PK_E_K1, -1);
    CHECK(lead.volume == 0xBF);
    r.turn(PK_E_ROW, 1); // WAVE: PULSE, the shapes, the noises (DUTY is on DETAIL)
    r.turn(PK_E_K1, 1);
    CHECK(lead.type == PK_WAVE);
    CHECK(lead.shape == 0); // SINE
    r.turn(PK_E_K1, 20);    // (past the last: the last, CRACKLE)
    CHECK(lead.type == PK_NOISE);
    CHECK(lead.shape == PK_NOISE_CRACKLE);
    r.turn(PK_E_K1, -1);
    CHECK(lead.shape == PK_NOISE_METAL);
    r.turn(PK_E_K1, -15);   // back to PULSE: its duty as it was
    CHECK(lead.type == PK_PULSE);
    CHECK(lead.shape == 0x40);
    r.turn(PK_E_ROW, 2); // FINE | CRU, then FLT: mode, cutoff, resonance, key tracking
    r.turn(PK_E_K1, 1);
    r.turn(PK_E_K2, -1);
    r.turn(PK_E_K3, 2);
    r.turn(PK_E_K4, 1);
    CHECK(lead.flt_mode == PK_FILTER_LOW);
    CHECK(lead.flt_cutoff == 0xFE);
    CHECK(lead.flt_reso == 4);
    CHECK(lead.flt_key == 1);
    r.turn(PK_E_ROW, 5); // PITCH, the last: a semitone a click, the time, glide, pan
    r.turn(PK_E_K1, -3);
    r.turn(PK_E_K3, 1);
    r.turn(PK_E_K4, -2);
    CHECK(lead.pitch_amt == -3);
    CHECK(lead.glide == 1);
    CHECK(lead.pan == -4);
    CHECK(lead.attack == 0); // (the envelope: on ENV)
    // the instrument's row: K1 picks which instrument; ALGO right, into its name
    r.turn(PK_E_ROW, -10);
    CHECK(r.ui.inst_col == 0);
    r.turn(PK_E_K1, 2);
    CHECK(r.ui.instrument == 2);
    PkInstrument& hat = r.song->instruments[2];
    r.turn(PK_E_COL, 1);
    r.turn(PK_E_K1, 1); // H -> I
    CHECK(std::string(hat.name) == "IAT");
    r.turn(PK_E_COL, 4); // the fifth letter: a space before it
    r.turn(PK_E_K1, 2);
    CHECK(std::string(hat.name) == "IAT B");
    r.turn(PK_E_K1, -2); // a space again: dropped, with the one before it
    CHECK(std::string(hat.name) == "IAT");
    r.turn(PK_E_COL, 20); // the last, the eighth, and no further
    r.turn(PK_E_K1, 1);
    CHECK(std::string(hat.name, PK_NAME) == "IAT    A");
    r.turn(PK_E_K1, -1);
    CHECK(r.ui.instrument == 2);
    r.turn(PK_E_ROW, 4);
    r.turn(PK_E_ROW, -10); // back up: the instrument, not its name
    CHECK(r.ui.inst_col == 0);
    r.turn(PK_E_ROW, 4);
    // TYPE is the engine: WAVES or NONE; the name stays
    r.turn(PK_E_ROW, -3);
    r.turn(PK_E_K1, -1);
    CHECK(r.song->instruments[2].type == PK_NONE);
    CHECK(r.song->instruments[2].name[0] == 'I');
    r.turn(PK_E_K1, 1);
    CHECK(r.song->instruments[2].type == PK_PULSE); // WAVES, a pulse first
    CHECK(r.song->instruments[2].shape == 0x80);
}

TEST_CASE("pocket ui: PROJECT's name, tempo, theme, save, load and new; SAVE is a quick save")
{
    Rig r;
    r.press(PK_B_GLO);
    r.turn(PK_E_COL, 5); // the name's sixth character
    r.turn(PK_E_K1, 2);  // ' ' -> B
    CHECK(std::string(r.song->name) == "DEMO B");
    r.turn(PK_E_ROW, 1);
    r.turn(PK_E_K2, 2);
    CHECK(r.song->tempo == 160);
    r.turn(PK_E_ROW, 2);
    r.turn(PK_E_K1, 2);
    CHECK(r.song->theme == 2);
    r.turn(PK_E_ROW, 1);
    r.turn(PK_E_K1, 2);
    CHECK(r.ui.slot == 2);
    r.turn(PK_E_ROW, 1);
    CHECK(r.press(PK_B_SEL).save == 3);
    r.turn(PK_E_ROW, 1);
    CHECK(r.press(PK_B_SEL).load == 3);
    r.turn(PK_E_ROW, 1);
    CHECK(r.press(PK_B_SEL).clear == 1);
    CHECK(r.press(PK_B_SAVE).save == 3);
}

TEST_CASE("pocket ui: the MIXER's knobs; EDIT clones, clears, transposes, copies and pastes the phrase")
{
    Rig r;
    r.press(PK_B_SEQ);
    r.turn(PK_E_COL, 2);
    r.turn(PK_E_K1, -1);
    r.turn(PK_E_K2, 3);
    r.turn(PK_E_K3, 1);
    r.turn(PK_E_K4, -1);
    CHECK(r.song->mix.volume[2] == 0xBF);
    CHECK(r.song->mix.pan[2] == 0x80 + 24);
    CHECK(r.song->mix.mute == 1u << 2);
    CHECK(r.song->mix.master == 0xFE);
    r.press(PK_B_HOME);
    r.press(PK_B_SEL); // phrase 00 from the song's first cell
    r.press(PK_B_EDIT);
    r.turn(PK_E_ROW, 1); // CLONE TO NEW
    CHECK(r.press(PK_B_SEL).edited);
    CHECK(r.ui.phrase == 7);
    CHECK(r.song->rows[0][0] == 7); // the cell now plays the clone
    CHECK(r.song->phrases[7].steps[0].note == r.song->phrases[0].steps[0].note);
    r.turn(PK_E_ROW, 2); // TRANSPOSE
    r.turn(PK_E_K1, 2);
    CHECK(r.song->phrases[7].steps[0].note == r.song->phrases[0].steps[0].note + 2);
    r.turn(PK_E_ROW, 1); // COPY
    r.press(PK_B_SEL);
    r.turn(PK_E_ROW, -2); // CLEAR
    r.press(PK_B_SEL);
    CHECK(r.song->phrases[7].steps[0].note == PK_NOTE_EMPTY);
    r.turn(PK_E_ROW, 3); // PASTE
    r.press(PK_B_SEL);
    CHECK(r.song->phrases[7].steps[0].note == r.song->phrases[0].steps[0].note + 2);
}

TEST_CASE("pocket ui: FX sets a track's filter, drive and send (ALGO the track) and the delay; LFO an instrument's")
{
    Rig r;
    r.turn(PK_E_COL, 1); // the bass's cell
    r.press(PK_B_FX);
    CHECK(r.ui.screen == PK_PG_FX);
    CHECK(r.ui.page_col == 1); // FX opens on the cursor's track
    r.turn(PK_E_K1, 1);
    CHECK(r.song->mix.filter[1] == PK_FILTER_LOW);
    r.turn(PK_E_ROW, 1);
    r.turn(PK_E_K1, -3); // a quick turn: eight a detent
    CHECK(r.song->mix.cutoff[1] == 0xFF - 24);
    r.turn(PK_E_ROW, 2); // DRIVE
    r.turn(PK_E_K1, 2);
    CHECK(r.song->mix.drive[1] == 4);
    r.turn(PK_E_ROW, 2); // SEND
    r.turn(PK_E_TAB, 1); // SELECT, on FX: track 3
    r.turn(PK_E_K1, 1);
    CHECK(r.song->mix.send[2] == 0x80); // from 00 the first click up: 80
    r.turn(PK_E_K1, 1);
    CHECK(r.song->mix.send[2] == 0x81);
    CHECK(r.song->mix.send[1] == 0);
    r.turn(PK_E_ROW, 9); // the last row: RETURN
    r.turn(PK_E_K1, -1);
    CHECK(r.song->mix.delay_return == 0xBF);
    r.turn(PK_E_ROW, -3); // TIME
    r.turn(PK_E_K1, 1);
    CHECK(r.song->mix.delay_time == 0xC9);
    CHECK(r.song->mix.delay_sync == 0);
    r.press(PK_B_SEL); // SEL on TIME: a note value at the tempo
    CHECK(r.song->mix.delay_sync == 1);
    r.turn(PK_E_K1, 1); // with SYNC a click is the next note value: C9 (1/16T) -> 1/32
    CHECK(pk_fx_delay_note(r.song->mix.delay_time) == 10);
    r.press(PK_B_SEL);
    CHECK(r.song->mix.delay_sync == 0);
    r.song->mix.delay_time = 0xC9;

    r.press(PK_B_HOME);
    r.turn(PK_E_TAB, 2); // INSTRUMENT 00, the lead
    r.press(PK_B_LFO);
    CHECK(r.ui.screen == PK_PG_LFO);
    PkInstrument& lead = r.song->instruments[0];
    auto lfo1 = [&](int d) { return lead.matrix[PK_SRC_LFO1][d]; };
    r.turn(PK_E_K1, 1); // LFO 1 under the cursor: its shape, rate, sync
    CHECK(lead.lfo_shape == 1);
    r.turn(PK_E_K3, 1);
    CHECK(lead.lfo_sync == 1);
    r.turn(PK_E_K2, 3); // the rate by note values
    CHECK(lead.lfo_rate == (3 * 255 + 5) / 11); // 1/4
    r.turn(PK_E_ROW, 1); // TO: what it moves, and how much
    r.turn(PK_E_K2, 1);  // (nothing: no amount to turn)
    for (int d = 0; d < PK_MX_DESTS; ++d) {
        CHECK(lfo1(d) == 0);
    }
    r.turn(PK_E_K1, 1);
    CHECK(lfo1(PK_DST_PITCH) == 0x40); // a target with no depth gets some
    r.turn(PK_E_K1, 1);
    CHECK(lfo1(PK_DST_PITCH) == 0); // the amount moves with the target
    CHECK(lfo1(PK_DST_CUTOFF) == 0x40);
    r.turn(PK_E_K1, 2); // (a quick turn: still a destination a click) past RESO to VOLUME
    CHECK(lfo1(PK_DST_VOLUME) == 0x40);
    r.turn(PK_E_K1, 5); // past PAN and a pulse's DUTY to WAVES' last: FOLD
    CHECK(lfo1(PK_DST_ENG2) == 0x40);
    CHECK(lfo1(PK_DST_VOLUME) == 0);
    r.turn(PK_E_K2, -1); // how much, signed
    CHECK(lfo1(PK_DST_ENG2) == 0x3F);
    r.turn(PK_E_K1, -9); // back to OFF: the amount gone
    for (int d = 0; d < PK_MX_DESTS; ++d) {
        CHECK(lfo1(d) == 0);
    }
    r.turn(PK_E_ROW, 1); // LFO 2, the same
    r.turn(PK_E_K1, 2);
    r.turn(PK_E_K3, 1);
    r.turn(PK_E_K2, 1);
    CHECK(lead.lfo2_shape == 2);
    CHECK(lead.lfo2_sync == 1);
    CHECK(lead.lfo2_rate == (7 * 255 + 5) / 11); // from 80 (1/8): 1/8T
    r.turn(PK_E_ROW, 1);
    r.turn(PK_E_K1, 5); // past VOLUME to PAN
    CHECK(lead.matrix[PK_SRC_LFO2][PK_DST_PAN] == 0x40);
    r.turn(PK_E_ROW, -10); // INS
    r.turn(PK_E_K1, 1);
    CHECK(r.ui.instrument == 1);
    CHECK(r.key(5, true).instrument == 1); // the keys play the page's instrument
    CHECK(r.press(PK_B_PLAY).play == PK_DO_PHRASE);
}

TEST_CASE("pocket ui: FX in detail: ALGO right opens the field's effect, K1-K4 a step a click, ALGO left back")
{
    Rig r;
    r.press(PK_B_FX);
    r.turn(PK_E_TAB, 1); // SELECT: track 2 (not the tabs)
    CHECK(r.ui.screen == PK_PG_FX);
    CHECK(r.ui.page_col == 1);
    r.turn(PK_E_ROW, 1);
    r.turn(PK_E_COL, 3); // a quick spin right: into the filter, no further
    CHECK(r.ui.fx_detail == 1);
    PkMix& m = r.song->mix;
    r.turn(PK_E_K1, 2);
    r.turn(PK_E_K2, -3); // no acceleration here: three steps
    r.turn(PK_E_K3, 5);
    CHECK(m.filter[1] == PK_FILTER_HIGH);
    CHECK(m.cutoff[1] == 0xFC);
    CHECK(m.resonance[1] == 0x25);
    r.turn(PK_E_ROW, 4); // PRESET does nothing in detail
    CHECK(r.ui.page_row == 1);
    r.turn(PK_E_TAB, 1); // SELECT in detail: the same effect, the next track
    CHECK(r.ui.page_col == 2);
    CHECK(r.ui.fx_detail == 1);
    r.turn(PK_E_COL, -1);
    CHECK(r.ui.fx_detail == 0);
    r.turn(PK_E_ROW, 2); // DRIVE
    r.turn(PK_E_COL, 1);
    CHECK(r.ui.fx_detail == 2);
    r.turn(PK_E_K1, 1);
    r.turn(PK_E_K2, -1);
    r.turn(PK_E_K3, -2);
    r.turn(PK_E_K4, 3);
    CHECK(m.drive[2] == 1);
    CHECK(m.tone[2] == 0xFE);
    CHECK(m.drive_mix[2] == 0xFD);
    CHECK(m.drive_out[2] == 0xC3);
    r.turn(PK_E_COL, -1);
    r.turn(PK_E_ROW, 2); // SEND: the delay
    r.turn(PK_E_COL, 1);
    CHECK(r.ui.fx_detail == 3);
    r.turn(PK_E_K1, 1);
    r.turn(PK_E_K2, 1);
    r.turn(PK_E_K3, 1);
    r.turn(PK_E_K4, -1);
    CHECK(m.send[2] == 0x80); // (from 00: a send that is heard)
    CHECK(m.delay_time == 0xC9);
    CHECK(m.delay_feedback == 0x81);
    CHECK(m.delay_tone == 0xBF);
    r.turn(PK_E_K1, -1);
    CHECK(m.send[2] == 0x7F);
    CHECK(r.key(0, true).note_track == 2); // the keys: through the track chosen here
    r.key(0, false);
    r.press(PK_B_FX); // FX again: back to the tab; opened again, the overview
    r.press(PK_B_FX);
    CHECK(r.ui.fx_detail == 0);
}

TEST_CASE("pocket ui: SELECT from SONG to PHRASE opens the phrase under the song's cursor")
{
    Rig r;
    r.turn(PK_E_ROW, 1);
    r.turn(PK_E_COL, 1); // row 01, the bass: phrase 05
    r.turn(PK_E_TAB, 1);
    CHECK(r.ui.screen == PK_SCR_PHRASE);
    CHECK(r.ui.phrase == 5);
    CHECK(r.ui.track == 1);
    r.turn(PK_E_TAB, -1);
    r.turn(PK_E_COL, 4); // track 6: an empty cell keeps the phrase shown before
    r.turn(PK_E_TAB, 1);
    CHECK(r.ui.phrase == 5);
    CHECK(r.ui.track == 1);
    CHECK(r.song->rows[1][5] == PK_EMPTY); // and makes none
}

TEST_CASE("pocket ui: ARP opens HELP at the part about the screen it was pressed on")
{
    Rig r;
    auto helpFrom = [&](int screen) {
        r.press(PK_B_HOME);
        if (screen < PK_TABS) {
            r.turn(PK_E_TAB, screen);
        } else {
            r.press(screen == PK_PG_FX ? PK_B_FX : screen == PK_PG_LFO ? PK_B_LFO : PK_B_SEQ);
        }
        REQUIRE(r.ui.screen == screen);
        r.press(PK_B_ARP);
        REQUIRE(r.ui.screen == PK_PG_HELP);
        const int top = r.ui.help_top;
        r.press(PK_B_ARP); // again: back
        CHECK(r.ui.screen == screen);
        return top;
    };
    const int song = helpFrom(PK_SCR_SONG), phrase = helpFrom(PK_SCR_PHRASE), inst = helpFrom(PK_SCR_INSTRUMENT);
    const int lfo = helpFrom(PK_PG_LFO), fx = helpFrom(PK_PG_FX), mixer = helpFrom(PK_PG_MIXER);
    CHECK(song > 0); // past the overview
    CHECK(song < phrase); // each its own part, in the help's order
    CHECK(phrase < inst);
    CHECK(inst < lfo);
    CHECK(lfo < fx);
    CHECK(fx < mixer);
}

TEST_CASE("pocket ui: PLAY plays what the screen came from: FX, MIXER, HELP over PHRASE loop the phrase")
{
    Rig r;
    r.turn(PK_E_TAB, 1); // PHRASE
    for (int button : {PK_B_FX, PK_B_SEQ, PK_B_ENV, PK_B_LFO, PK_B_GLO}) {
        r.press(button);
        CHECK(r.press(PK_B_PLAY).play == PK_DO_PHRASE);
        r.press(PK_B_ARP); // HELP over the page: still the phrase
        CHECK(r.press(PK_B_PLAY).play == PK_DO_PHRASE);
        r.press(PK_B_ARP);
        r.press(button); // back to PHRASE
    }
    r.press(PK_B_ARP); // HELP straight over PHRASE
    CHECK(r.press(PK_B_PLAY).play == PK_DO_PHRASE);
    r.press(PK_B_ARP);
    r.press(PK_B_HOME); // and over SONG: the song
    for (int button : {PK_B_FX, PK_B_SEQ, PK_B_ARP, PK_B_LFO}) {
        r.press(button);
        CHECK(r.press(PK_B_PLAY).play == PK_DO_SONG);
        r.press(button);
    }
}

TEST_CASE("pocket ui: SELECT turned several clicks to PHRASE opens the song cursor's phrase too")
{
    Rig r;
    r.song->rows[3][2] = 0x13; // phrase 19 decimal, under the cursor
    r.turn(PK_E_ROW, 3);
    r.turn(PK_E_COL, 2);
    r.turn(PK_E_TAB, -3); // SONG - 3 = PHRASE
    CHECK(r.ui.screen == PK_SCR_PHRASE);
    CHECK(r.ui.phrase == 0x13);
    CHECK(r.ui.track == 2);
    r.press(PK_B_HOME);
    r.turn(PK_E_TAB, 5); // SONG + 5 = PHRASE
    CHECK(r.ui.phrase == 0x13);
    r.press(PK_B_HOME);
    r.turn(PK_E_TAB, 2); // INSTRUMENT: no phrase looked up
    CHECK(r.ui.screen == PK_SCR_INSTRUMENT);
}

TEST_CASE("pocket ui: on SONG, K1 below 00 (or K2 below it) leaves the cell empty")
{
    Rig r;
    CHECK(r.song->rows[0][0] == 0);
    r.turn(PK_E_K1, -1);
    CHECK(r.song->rows[0][0] == PK_EMPTY);
    r.turn(PK_E_K1, 1); // back: the phrase used last
    CHECK(r.song->rows[0][0] == 0);
    r.turn(PK_E_COL, 1); // phrase 01
    r.turn(PK_E_K2, -1); // 01 - 16: below 00
    CHECK(r.song->rows[0][1] == PK_EMPTY);
    r.turn(PK_E_K1, -1); // an empty cell, turned either way, takes the phrase used last
    CHECK(r.song->rows[0][1] == 0x00);
}

TEST_CASE("pocket ui: EDIT on INSTRUMENT opens the MATRIX (EDIT again: back); elsewhere the phrase's tools")
{
    Rig r;
    r.press(PK_B_EDIT); // on SONG: the phrase tools
    CHECK(r.ui.screen == PK_PG_EDIT);
    r.press(PK_B_EDIT);
    r.turn(PK_E_TAB, 2); // INSTRUMENT
    r.press(PK_B_EDIT);
    CHECK(r.ui.screen == PK_PG_MATRIX);
    r.press(PK_B_EDIT);
    CHECK(r.ui.screen == PK_SCR_INSTRUMENT);
}

TEST_CASE("pocket ui: ENV sets both envelopes, ENV 1's REPEAT and what ENV 2 moves; its first row the instrument")
{
    Rig r;
    r.turn(PK_E_TAB, 2);
    r.press(PK_B_ENV); // ENV 1 under the cursor: K1-K4 at once
    PkInstrument& in = r.song->instruments[0];
    r.turn(PK_E_K1, 1);
    r.turn(PK_E_K2, -1);
    r.turn(PK_E_K3, 1);
    r.turn(PK_E_K4, 2);
    CHECK(in.attack == 1);
    CHECK(in.decay == 0x4F);
    CHECK(in.sustain == 0xA1);
    CHECK(in.release == 4);
    r.turn(PK_E_ROW, 1);
    r.turn(PK_E_K1, 1);
    CHECK(in.repeat == 1);
    r.turn(PK_E_ROW, 1); // ENV 2
    r.turn(PK_E_K1, 1);
    r.turn(PK_E_K2, -1);
    r.turn(PK_E_K3, 1);
    r.turn(PK_E_K4, -1);
    CHECK(in.env2_a == 1);
    CHECK(in.env2_d == 0x3F);
    CHECK(in.env2_s == 1);
    CHECK(in.env2_r == 0x1F);
    r.turn(PK_E_ROW, 1); // TO
    r.turn(PK_E_K1, 2);
    r.turn(PK_E_K2, 1);
    CHECK(in.matrix[PK_SRC_ENV2][PK_DST_CUTOFF] == 0x41);
    r.turn(PK_E_ROW, -10); // the instrument
    r.turn(PK_E_K1, 1);
    CHECK(r.ui.instrument == 1);
    r.press(PK_B_ENV);
    CHECK(r.ui.screen == PK_SCR_INSTRUMENT);
}

TEST_CASE("pocket ui: DETAIL sets the engine's own (WAVES: OSC and SWEEP); EDIT there opens the MATRIX")
{
    Rig r;
    r.turn(PK_E_TAB, 3); // DETAIL, the lead (PULSE)
    REQUIRE(r.ui.screen == PK_SCR_DETAIL);
    PkInstrument& in = r.song->instruments[0];
    CHECK(r.ui.dtl_row == 0); // the first row: the engine's own, WAVES' OSC (no instrument line here)
    r.turn(PK_E_K1, 1);       // DUTY (a pulse's), SUB, DETUNE, FOLD
    r.turn(PK_E_K2, 1);
    r.turn(PK_E_K3, 2);
    r.turn(PK_E_K4, 1);
    CHECK(in.shape == 0x41);
    CHECK(in.engine[PK_WV_SUB] == 1);
    CHECK(in.engine[PK_WV_DETUNE] == 4); // (two clicks at once: double)
    CHECK(in.engine[PK_WV_FOLD] == 1);
    r.turn(PK_E_ROW, 1); // SWEEP
    r.turn(PK_E_K1, 1);
    CHECK(in.sweep == 1);
    r.turn(PK_E_ROW, 5);
    CHECK(r.ui.dtl_row == 1); // (the last)
    in.env2_a = 1;
    in.lfo2_shape = 2;
    CHECK(r.key(5, true).instrument == 0); // the keys play the screen's instrument
    CHECK(r.press(PK_B_PLAY).play == PK_DO_PHRASE);
    r.press(PK_B_PLAY);

    r.press(PK_B_EDIT); // the MATRIX: LFO 1 > PITCH under the cursor
    REQUIRE(r.ui.screen == PK_PG_MATRIX);
    r.turn(PK_E_K1, 1); // from nothing: 40
    CHECK(in.matrix[PK_SRC_LFO1][PK_DST_PITCH] == 0x40);
    r.turn(PK_E_K1, 1);
    CHECK(in.matrix[PK_SRC_LFO1][PK_DST_PITCH] == 0x41);
    r.turn(PK_E_COL, 2); // ENV 2
    r.turn(PK_E_ROW, 1); // CUTOFF
    r.turn(PK_E_K1, -1);
    CHECK(in.matrix[PK_SRC_ENV2][PK_DST_CUTOFF] == -0x40);
    r.press(PK_B_REC); // cleared
    CHECK(in.matrix[PK_SRC_ENV2][PK_DST_CUTOFF] == 0);
    r.turn(PK_E_ROW, 10); // down to WAVES' last: FOLD
    CHECK(r.ui.mx_row == PK_DST_ENG2);
    r.turn(PK_E_COL, 10);
    CHECK(r.ui.mx_col == PK_SRC_RAND);
    r.turn(PK_E_K1, 1);
    CHECK(in.matrix[PK_SRC_RAND][PK_DST_ENG2] == 0x40);
    r.turn(PK_E_ROW, -1); // a pulse's DUTY
    r.turn(PK_E_K1, -1);
    CHECK(in.matrix[PK_SRC_RAND][PK_DST_ENG1] == -0x40);
    r.turn(PK_E_ROW, 1);
    CHECK(r.key(5, true).instrument == 0);
    r.press(PK_B_EDIT); // back to DETAIL
    CHECK(r.ui.screen == PK_SCR_DETAIL);
    r.press(PK_B_EDIT); // again: the matrix, its cursor where it was
    CHECK(r.ui.mx_row == PK_DST_ENG2);
    r.press(PK_B_EDIT);

    // another kind of the same engine (PULSE -> TRIANGLE): WAVES' settings and the engine rows stay
    r.turn(PK_E_TAB, -1); // INSTRUMENT
    REQUIRE(r.ui.screen == PK_SCR_INSTRUMENT);
    r.turn(PK_E_ROW, 2); // WAVE
    r.turn(PK_E_K1, 2);
    CHECK(in.type == PK_WAVE);
    CHECK(in.shape == 1);
    CHECK(in.engine[PK_WV_DUTY_KEPT] == 0x41);
    CHECK(in.engine[PK_WV_SUB] == 1);
    CHECK(in.sweep == 1);
    CHECK(in.matrix[PK_SRC_RAND][PK_DST_ENG2] == 0x40);
    CHECK(in.matrix[PK_SRC_RAND][PK_DST_ENG1] == -0x40); // kept, though a triangle has no duty
    r.turn(PK_E_K1, -2); // back to the pulse: its duty again
    CHECK(in.type == PK_PULSE);
    CHECK(in.shape == 0x41);
    // a new engine (NONE): its own settings and the matrix's engine rows from nothing; what all share stays
    r.turn(PK_E_ROW, -1); // TYPE
    r.turn(PK_E_K1, -1);
    CHECK(in.type == PK_NONE);
    CHECK(in.sweep == 0);
    CHECK(in.engine[PK_WV_SUB] == 0);
    CHECK(in.matrix[PK_SRC_RAND][PK_DST_ENG2] == 0);
    CHECK(in.matrix[PK_SRC_RAND][PK_DST_ENG1] == 0);
    CHECK(in.matrix[PK_SRC_LFO1][PK_DST_PITCH] == 0x41);
    CHECK(in.env2_a == 1);
    CHECK(in.lfo2_shape == 2);
    CHECK(std::string(in.name, 4) == "LEAD");
}

TEST_CASE("pocket ui: TYPE goes on to SHARK: its saws on INSTRUMENT, the rest on DETAIL, its rows in the MATRIX")
{
    Rig r;
    r.turn(PK_E_TAB, 2);
    PkInstrument& in = r.song->instruments[0];
    in.matrix[PK_SRC_LFO1][PK_DST_PAN] = 0x20;
    in.matrix[PK_SRC_LFO1][PK_DST_ENG2] = 0x20;
    r.turn(PK_E_ROW, 1);
    r.turn(PK_E_K1, 1);
    CHECK(in.type == PK_SHARK);
    CHECK(pk_shark_saws(&in) == 7); // its defaults
    CHECK(in.engine[PK_SH_DETUNE] == 0x70);
    CHECK(in.matrix[PK_SRC_LFO1][PK_DST_PAN] == 0x20);
    CHECK(in.matrix[PK_SRC_LFO1][PK_DST_ENG2] == 0);
    r.turn(PK_E_ROW, 1); // SAWS: odd, 1 to 9
    r.turn(PK_E_K1, 1);
    CHECK(in.engine[PK_SH_SAWS] == 9);
    r.turn(PK_E_K1, 1);
    CHECK(in.engine[PK_SH_SAWS] == 9);
    r.turn(PK_E_K1, -9);
    CHECK(in.engine[PK_SH_SAWS] == 1);
    r.turn(PK_E_K1, 3);
    CHECK(in.engine[PK_SH_SAWS] == 7);
    r.turn(PK_E_TAB, 1);
    r.turn(PK_E_K1, 1);
    r.turn(PK_E_K2, -1);
    r.turn(PK_E_K3, 1);
    r.turn(PK_E_K4, 1); // (nothing)
    CHECK(in.engine[PK_SH_DETUNE] == 0x71);
    CHECK(in.engine[PK_SH_MIX] == 0xAF);
    CHECK(in.engine[PK_SH_SPREAD] == 0xC1);
    r.press(PK_B_EDIT);
    r.turn(PK_E_ROW, 10);
    CHECK(r.ui.mx_row == PK_DST_ENG2); // SPREAD
    r.turn(PK_E_K1, 1);
    CHECK(in.matrix[PK_SRC_LFO1][PK_DST_ENG2] == 0x40);
}

TEST_CASE("pocket ui: TIDAL's ratio on INSTRUMENT, the rest on DETAIL, FINE signed")
{
    Rig r;
    r.turn(PK_E_TAB, 2);
    PkInstrument& in = r.song->instruments[0];
    r.turn(PK_E_ROW, 1);
    r.turn(PK_E_K1, 2);
    CHECK(in.type == PK_TIDAL);
    r.turn(PK_E_K1, -3); // (all the way to NONE and back: an engine starts from its defaults)
    r.turn(PK_E_K1, 3);
    CHECK(in.type == PK_TIDAL);
    r.turn(PK_E_ROW, 1);
    r.turn(PK_E_K1, 1);
    CHECK(pk_tidal_ratio(&in) == 1.41f);
    r.turn(PK_E_K1, 50);
    CHECK(pk_tidal_ratio(&in) == 14.0f);
    r.turn(PK_E_TAB, 1);
    r.turn(PK_E_K1, 1);
    r.turn(PK_E_K2, 1);
    r.turn(PK_E_K3, -1);
    r.turn(PK_E_K4, -1);
    CHECK(in.engine[PK_TD_INDEX] == 0x71);
    CHECK(in.engine[PK_TD_FEEDBACK] == 1);
    CHECK(in.engine[PK_TD_DECAY] == 0x5F);
    CHECK(static_cast<std::int8_t>(in.engine[PK_TD_FINE]) == -1);
    for (int i = 0; i < 20; ++i) {
        r.turn(PK_E_K4, -3);
    }
    CHECK(static_cast<std::int8_t>(in.engine[PK_TD_FINE]) == -127);
}

TEST_CASE("pocket ui: BREAK's shape on INSTRUMENT, the rest on DETAIL")
{
    Rig r;
    r.turn(PK_E_TAB, 2);
    PkInstrument& in = r.song->instruments[0];
    r.turn(PK_E_ROW, 1);
    r.turn(PK_E_K1, 3);
    CHECK(in.type == PK_BREAK);
    r.turn(PK_E_ROW, 1);
    r.turn(PK_E_K1, 1);
    CHECK(in.engine[PK_BK_SHAPE] == PK_BR_SQUARE);
    r.turn(PK_E_K1, 50);
    CHECK(in.engine[PK_BK_SHAPE] == PK_BR_RESO3);
    r.turn(PK_E_TAB, 1);
    r.turn(PK_E_K1, 1);
    r.turn(PK_E_K2, 1);
    r.turn(PK_E_K3, -1);
    CHECK(in.engine[PK_BK_AMOUNT] == 0xC1);
    CHECK(in.engine[PK_BK_DECAY] == 0x61);
    CHECK(in.engine[PK_BK_FLOOR] == 0x7F);
}

TEST_CASE("pocket ui: GROVE's hit on INSTRUMENT, the body on DETAIL")
{
    Rig r;
    r.turn(PK_E_TAB, 2);
    PkInstrument& in = r.song->instruments[0];
    r.turn(PK_E_ROW, 1);
    r.turn(PK_E_K1, 4);
    CHECK(in.type == PK_GROVE);
    r.turn(PK_E_ROW, 1);
    r.turn(PK_E_K1, 50);
    CHECK(in.engine[PK_GB_HIT] == PK_GV_BREATH);
    r.turn(PK_E_TAB, 1);
    r.turn(PK_E_K1, 1);
    r.turn(PK_E_K2, -1);
    r.turn(PK_E_K3, 1);
    r.turn(PK_E_K4, -1);
    CHECK(in.engine[PK_GB_HARD] == 0x61);
    CHECK(in.engine[PK_GB_DAMP] == 0x5F);
    CHECK(in.engine[PK_GB_MATERIAL] == 0x56);
    CHECK(in.engine[PK_GB_PLACE] == 0x5F);
}

TEST_CASE("pocket ui: CEPH's table on INSTRUMENT, the rest on DETAIL; WARP is chosen by name")
{
    Rig r;
    r.turn(PK_E_TAB, 2);
    PkInstrument& in = r.song->instruments[0];
    r.turn(PK_E_ROW, 1);
    r.turn(PK_E_K1, 5);
    CHECK(in.type == PK_CEPH);
    r.turn(PK_E_ROW, 1);
    r.turn(PK_E_K1, 50);
    CHECK(in.engine[PK_CP_TABLE] == PK_CP_TABLES - 1);
    r.turn(PK_E_TAB, 1);
    r.turn(PK_E_K1, 1);
    r.turn(PK_E_K2, 1);
    r.turn(PK_E_K3, 1);
    CHECK(in.engine[PK_CP_POSITION] == 0x61);
    CHECK(in.engine[PK_CP_WARP] == PK_CW_RIP);
    CHECK(in.engine[PK_CP_AMOUNT] == 1);
    r.turn(PK_E_K2, 50);
    CHECK(in.engine[PK_CP_WARP] == PK_CW_SYNC); // (the last)
}

TEST_CASE("pocket ui: WINDS' SOUND sets the instrument up; another engine after it is not left with its vibrato")
{
    Rig r;
    r.turn(PK_E_TAB, 2);
    for (int k = 0; k < 8; ++k) {
        r.turn(PK_E_K1, 1); // instrument 08, an empty slot
    }
    PkInstrument& in = r.song->instruments[8];
    r.turn(PK_E_ROW, 1);
    r.turn(PK_E_K1, PK_ENG_WINDS);
    CHECK(in.type == PK_WINDS);
    CHECK(in.engine[PK_WD_SOUND] == PK_WD_FLUTE);
    CHECK(in.attack != 0);
    CHECK(in.volume == 0xC0);
    CHECK(in.matrix[PK_SRC_LFO1][PK_DST_PITCH] != 0);
    r.turn(PK_E_ROW, 1);
    r.turn(PK_E_K1, 2);
    CHECK(in.engine[PK_WD_SOUND] == PK_WD_VIOLIN);
    r.turn(PK_E_ROW, -1);
    r.turn(PK_E_K1, -1); // CEPH: its own envelope and no vibrato
    CHECK(in.type == PK_CEPH);
    CHECK(in.attack == 0);
    CHECK(in.matrix[PK_SRC_LFO1][PK_DST_PITCH] == 0);
    in.attack = 0x30; // one set by hand stays, both ways
    r.turn(PK_E_K1, 1);
    CHECK(in.type == PK_WINDS);
    CHECK(in.attack == 0x30);
    r.turn(PK_E_K1, -1);
    CHECK(in.attack == 0x30);
}

TEST_CASE("pocket ui: DRUMS' kit and its one drum on INSTRUMENT, the knobs on DETAIL")
{
    Rig r;
    r.turn(PK_E_TAB, 2);
    PkInstrument& in = r.song->instruments[0];
    r.turn(PK_E_ROW, 1);
    r.turn(PK_E_K1, 20); // the last engine
    CHECK(in.type == PK_DRUMS);
    CHECK(in.engine[PK_DM_TUNE] == 0x80);
    r.turn(PK_E_ROW, 1);
    r.turn(PK_E_K1, 1);
    CHECK(in.engine[PK_DM_KIT] == PK_DK_909);
    r.turn(PK_E_COL, 1); // ALGO right: the drum
    r.turn(PK_E_K1, 2);
    CHECK(in.engine[PK_DM_DRUM] == 1 + PK_DR_SNARE);
    r.turn(PK_E_K1, -5);
    CHECK(in.engine[PK_DM_DRUM] == 0);
    r.turn(PK_E_TAB, 1);
    r.turn(PK_E_K1, 1);
    r.turn(PK_E_K4, -1);
    CHECK(in.engine[PK_DM_TUNE] == 0x81);
    CHECK(in.engine[PK_DM_SNAP] == 0x7F);
}

TEST_CASE("pocket ui: MIDI OUT is left of NONE; its channel, its volume, and nothing else")
{
    Rig r;
    r.turn(PK_E_TAB, 2);
    PkInstrument& in = r.song->instruments[0];
    r.turn(PK_E_ROW, 1);
    r.turn(PK_E_K1, -1); // WAVES -> NONE
    CHECK(in.type == PK_NONE);
    r.turn(PK_E_K1, -1);
    CHECK(in.type == PK_MIDI);
    r.turn(PK_E_K1, -1); // (the end of the list)
    CHECK(in.type == PK_MIDI);
    r.turn(PK_E_ROW, 1);
    r.turn(PK_E_K1, 3);
    CHECK(in.engine[PK_MO_CHANNEL] == 3);
    r.turn(PK_E_K1, 30);
    CHECK(in.engine[PK_MO_CHANNEL] == 15);
    r.turn(PK_E_ROW, 5); // (no row after it)
    CHECK(r.ui.inst_row == 2);
    r.turn(PK_E_TAB, 1);
    r.turn(PK_E_K1, 5); // DETAIL: nothing to turn
    CHECK(in.engine[1] == 0);
    r.turn(PK_E_TAB, -1);
    r.turn(PK_E_ROW, -1);
    r.turn(PK_E_K1, 1);
    CHECK(in.type == PK_NONE);
    r.turn(PK_E_K1, 1);
    CHECK(in.type == PK_PULSE);
}

TEST_CASE("pocket ui: PLAY plays the song row or the phrase on screen, or stops")
{
    Rig r;
    PkUiOut o = r.press(PK_B_PLAY);
    CHECK(o.play == PK_DO_SONG);
    r.play(o, 100);
    CHECK(r.press(PK_B_PLAY).play == PK_DO_STOP);
    pk_seq_stop(&r.seq);
    r.play(PkUiOut{}, 256);
    r.press(PK_B_SEL);
    o = r.press(PK_B_PLAY);
    CHECK(o.play == PK_DO_PHRASE);
    CHECK(o.id == 0);
}

TEST_CASE("pocket ui: the longest target on a TO row, with another, leaves room for its amount")
{
    Rig r;
    r.turn(PK_E_TAB, 2);
    r.song->instruments[0] = pk_instrument(PK_CEPH, "CEPH");
    r.song->instruments[0].matrix[PK_SRC_LFO1][PK_DST_ENG1] = 0x40;
    r.song->instruments[0].matrix[PK_SRC_LFO1][PK_DST_ENG2] = 0x20;
    r.press(PK_B_LFO);
    checkGolden("lfo_two_targets", r.screen());
}

TEST_CASE("pocket ui: every screen matches its golden image")
{
    {
        Rig r;
        r.turn(PK_E_ROW, 1);
        r.turn(PK_E_COL, 2);
        checkGolden("song", r.screen());
        PkUiOut o{};
        o.play = PK_DO_SONG;
        r.play(o, 4725 * 21 + 10); // row 01, its sixth step
        checkGolden("song_playing", r.screen());
    }
    {
        Rig r;
        r.press(PK_B_SEL);
        r.turn(PK_E_ROW, 4);
        r.turn(PK_E_COL, 3);
        PkUiOut o{};
        o.play = PK_DO_PHRASE;
        r.play(o, 4725 * 6 + 10);
        checkGolden("phrase_playing", r.screen());
    }
    {
        Rig r;
        r.turn(PK_E_TAB, 2); // the lead, PULSE
        r.turn(PK_E_ROW, 2);
        checkGolden("instrument_pulse", r.screen());
        r.turn(PK_E_ROW, -2);
        r.turn(PK_E_K1, 3); // the pad, WAVE TRIANGLE
        r.turn(PK_E_ROW, 4);
        checkGolden("instrument_wave", r.screen());
        r.turn(PK_E_ROW, -4);
        r.turn(PK_E_K1, -1); // the hat, NOISE SHORT
        checkGolden("instrument_noise", r.screen());
    }
    {
        Rig r;
        r.turn(PK_E_TAB, 2);
        r.song->instruments[0].matrix[PK_SRC_ENV2][PK_DST_CUTOFF] = 0x50;
        r.press(PK_B_ENV);
        checkGolden("env", r.screen());
    }
    {
        Rig r;
        r.press(PK_B_GLO);
        checkGolden("project", r.screen());
        r.press(PK_B_SAVE);
        pk_ui_say(&r.ui, "SAVED TO SLOT 1"); // the app saves, then shows the slot's song
        r.ui.slot_used = 1u;
        std::memcpy(r.ui.slot_name[0], "DEMO", 5);
        checkGolden("project_saved", r.screen());
    }
    {
        Rig r;
        r.press(PK_B_ARP);
        checkGolden("help", r.screen()); // from SONG: its part
        r.press(PK_B_ARP);
        r.turn(PK_E_TAB, 1);
        r.press(PK_B_ARP);
        checkGolden("help_phrase", r.screen());
    }
    {
        Rig r;
        r.press(PK_B_SEQ);
        r.song->mix.volume[1] = 0x90;
        r.song->mix.pan[1] = 0x50;
        r.song->mix.mute = 1u << 3;
        const std::uint8_t meters[PK_TRACKS] = {200, 120, 60, 0, 0, 0, 0, 0};
        for (int t = 0; t < PK_TRACKS; ++t) {
            r.ui.meter[t] = meters[t];
        }
        checkGolden("mixer", r.screen());
    }
    {
        Rig r;
        r.press(PK_B_SEL);
        r.press(PK_B_EDIT);
        checkGolden("edit", r.screen());
        r.press(PK_B_FX);
        r.song->mix.filter[0] = PK_FILTER_LOW;
        r.song->mix.cutoff[0] = 0x90;
        r.song->mix.resonance[0] = 0x60;
        r.song->mix.drive[2] = 0x30;
        r.song->mix.send[0] = 0x80;
        r.turn(PK_E_ROW, 1);
        checkGolden("fx", r.screen());
        r.turn(PK_E_ROW, 1);        // the cutoff's row: ALGO right, the filter in detail
        r.turn(PK_E_COL, 1);
        r.song->mix.resonance[0] = 0xC0;
        checkGolden("fx_filter", r.screen());
        r.turn(PK_E_COL, -1);
        r.turn(PK_E_TAB, 2);        // track 3, its drive
        r.turn(PK_E_ROW, 2);
        r.turn(PK_E_COL, 1);
        r.song->mix.drive_mix[2] = 0xC0;
        checkGolden("fx_drive", r.screen());
        r.turn(PK_E_COL, -1);
        r.turn(PK_E_TAB, -2);       // track 1, the delay
        r.turn(PK_E_ROW, 5);
        r.turn(PK_E_COL, 1);
        checkGolden("fx_delay", r.screen());
    }
    {
        Rig r;
        r.turn(PK_E_TAB, 2);
        PkInstrument& lead = r.song->instruments[0];
        lead.matrix[PK_SRC_LFO1][PK_DST_PITCH] = 0x50;
        lead.lfo_shape = 1;
        lead.lfo_rate = 0x80;
        r.press(PK_B_LFO);
        r.turn(PK_E_ROW, 3);
        checkGolden("lfo", r.screen());
        lead.lfo_shape = 4;
        lead.lfo_sync = 1;
        lead.matrix[PK_SRC_LFO1][PK_DST_PITCH] = 0;
        lead.matrix[PK_SRC_LFO1][PK_DST_ENG1] = -0x50;
        lead.matrix[PK_SRC_LFO1][PK_DST_PAN] = 0x20; // a second route: TARGET says +1
        checkGolden("lfo_random_sync", r.screen());
    }
    {
        Rig r;
        r.turn(PK_E_TAB, 2);
        PkInstrument& lead = r.song->instruments[0];
        lead.flt_mode = PK_FILTER_LOW;
        lead.flt_cutoff = 0x80;
        lead.flt_reso = 0xA0;
        lead.flt_key = 0x40;
        lead.env2_a = 0x10;
        lead.env2_d = 0x60;
        lead.env2_s = 0x30;
        lead.env2_r = 0x40;
        lead.lfo2_shape = 1;
        lead.matrix[PK_SRC_ENV2][PK_DST_CUTOFF] = 0x50;
        lead.matrix[PK_SRC_LFO2][PK_DST_PAN] = -0x30;
        lead.matrix[PK_SRC_KEY][PK_DST_PITCH] = 0x7F;
        lead.pitch_amt = 12;
        lead.pitch_time = 0x30;
        lead.pan = -0x20;
        lead.sweep = 0x10;
        r.turn(PK_E_ROW, 4); // FLT
        checkGolden("instrument_filter", r.screen());
        r.turn(PK_E_ROW, -4);
        r.turn(PK_E_COL, 2); // its name's second letter
        checkGolden("instrument_name", r.screen());
        r.turn(PK_E_COL, -2);
        r.turn(PK_E_TAB, 1); // DETAIL
        lead.engine[PK_WV_SUB] = 0x60;
        lead.engine[PK_WV_FOLD] = 0x30;
        checkGolden("detail", r.screen());
        r.turn(PK_E_TAB, -1); // INSTRUMENT: the pad, a WAVE (nothing of its own yet)
        r.turn(PK_E_ROW, -5);
        r.turn(PK_E_K1, 3);
        r.turn(PK_E_TAB, 1);
        checkGolden("detail_wave", r.screen());
        r.song->instruments[3] = pk_instrument(PK_SHARK, "SHARK");
        checkGolden("detail_shark", r.screen());
        r.turn(PK_E_TAB, -1);
        r.turn(PK_E_ROW, 2);
        checkGolden("instrument_shark", r.screen());
        r.song->instruments[3] = pk_instrument(PK_TIDAL, "TIDAL");
        r.song->instruments[3].engine[PK_TD_RATIO] = 7;
        r.song->instruments[3].engine[PK_TD_FINE] = 0xF8;
        checkGolden("instrument_tidal", r.screen());
        r.turn(PK_E_TAB, 1);
        checkGolden("detail_tidal", r.screen());
        r.song->instruments[3] = pk_instrument(PK_BREAK, "BREAK");
        r.song->instruments[3].engine[PK_BK_SHAPE] = PK_BR_RESO1;
        checkGolden("detail_break", r.screen());
        r.turn(PK_E_TAB, -1);
        r.song->instruments[3].engine[PK_BK_SHAPE] = PK_BR_SAW;
        checkGolden("instrument_break", r.screen());
        r.song->instruments[3] = pk_instrument(PK_GROVE, "GROVE");
        checkGolden("instrument_grove", r.screen());
        r.turn(PK_E_TAB, 1);
        checkGolden("detail_grove", r.screen());
        r.song->instruments[3] = pk_instrument(PK_CEPH, "CEPH");
        r.song->instruments[3].engine[PK_CP_TABLE] = 2;
        r.song->instruments[3].engine[PK_CP_WARP] = PK_CW_SYNC;
        r.song->instruments[3].engine[PK_CP_AMOUNT] = 0x40;
        checkGolden("detail_ceph", r.screen());
        r.song->instruments[3].engine[PK_CP_TABLE] = 5;
        r.song->instruments[3].engine[PK_CP_AMOUNT] = 0;
        r.ui.position = 1 + 0xD0; // a note is sounding there
        checkGolden("detail_ceph_playing", r.screen());
        r.ui.position = 0;
        r.turn(PK_E_TAB, -1);
        checkGolden("instrument_ceph", r.screen());
        r.song->instruments[3] = pk_instrument(PK_WINDS, "WINDS");
        pk_winds_sound(&r.song->instruments[3], PK_WD_CELLO);
        checkGolden("instrument_winds", r.screen());
        r.turn(PK_E_TAB, 1);
        checkGolden("detail_winds", r.screen());
        r.song->instruments[3] = pk_instrument(PK_DRUMS, "DRUMS");
        checkGolden("detail_drums", r.screen());
        r.turn(PK_E_TAB, -1);
        checkGolden("instrument_drums", r.screen());
        r.song->instruments[3] = pk_instrument(PK_MIDI, "SYNTH");
        r.song->instruments[3].engine[PK_MO_CHANNEL] = 9;
        checkGolden("instrument_midi", r.screen());
        r.turn(PK_E_ROW, -2);
        r.turn(PK_E_TAB, 1);
        r.turn(PK_E_TAB, -1);
        r.turn(PK_E_K1, -3);
        r.turn(PK_E_TAB, 1);
        r.press(PK_B_EDIT);
        r.turn(PK_E_COL, 2); // ENV 2 > CUTOFF
        r.turn(PK_E_ROW, 1);
        checkGolden("matrix", r.screen());
        r.turn(PK_E_ROW, 1); // RESO, with the filter off: a warning
        lead.flt_mode = PK_FILTER_OFF;
        checkGolden("matrix_filter_off", r.screen());
    }
    {
        Rig r;
        r.song->theme = 2; // AMBER
        r.press(PK_B_SEL);
        checkGolden("phrase_amber", r.screen());
        r.song->theme = 4; // PAPER
        checkGolden("phrase_paper", r.screen());
    }
}

TEST_CASE("pocket ui: the sounding key's release is found among every key let go, a new key pressed or not")
{
    Rig r;
    auto poll = [&](int down, std::uint32_t up) {
        PkInput in{};
        in.key_down = static_cast<std::int8_t>(down);
        in.keys_up = up;
        return pk_ui_input(&r.ui, r.song.get(), &r.seq, &in);
    };
    CHECK(poll(10, 0).note >= 0); // key 10 sounds
    PkUiOut o = poll(-1, 1u << 3 | 1u << 10); // a lower key and the sounding one, let go together
    CHECK(o.release == 1);
    CHECK(r.ui.sounding_key == -1);
    CHECK(poll(10, 0).note >= 0);
    o = poll(12, 1u << 10); // let go of 10 and press 12 in one poll: 10 released, 12 sounds
    CHECK(o.release == 1);
    CHECK(o.note >= 0);
    CHECK(r.ui.sounding_key == 12);
    CHECK(poll(-1, 1u << 10).release == 0); // a key that is not sounding: nothing
    CHECK(poll(-1, 1u << 12).release == 1);
}
