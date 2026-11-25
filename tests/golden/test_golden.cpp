// Golden-screen tests (PLAN.md §5.3, M0.7).
//
// Each case replays an input log through the real controller grammar and the
// app shell on a new project, headless (no window, no audio), and compares the
// final frame pixel for pixel with a PNG stored next to this file. Everything on this path is integer
// drawing, so the result is identical on every platform.
//
// When a screen changes on purpose, regenerate the references:
//   set TRACKER_UPDATE_GOLDENS=1 and run the `golden` test, then review the
//   changed PNGs in the diff before committing.
// A failing case writes <name>.actual.png into the build folder.

#include "tracker/engine/document.hpp"
#include "tracker/engine/sample/sample_library.hpp"
#include "tracker/engine/sample/starter_kit.hpp"
#include "tracker/ui/shell/app_shell.hpp"
#include "tracker/ui/framebuffer.hpp"
#include "tracker/ui/input/input_log.hpp"
#include "tracker/ui/input/pad_grammar.hpp"
#include "tracker/ui/palette.hpp"
#include "tracker/ui/png.hpp"
#include "tracker/ui/test_screen.hpp"

#include <doctest.h>

#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#include <stb_image.h>

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using namespace tracker;
using namespace tracker::ui;

namespace {

enum class Start { Phrase, Song, Instrument, Project, Table, Groove, LayoutTest };

struct Case {
    const char* name;
    Start start;
    const char* log; // nullptr: render one frame with no input
};

constexpr Case kCases[] = {
    {"layout_test", Start::LayoutTest, nullptr},
    {"phrase_new_project", Start::Phrase, nullptr},
    {"phrase_edit", Start::Phrase, "phrase_edit.log"},
    {"phrase_commands", Start::Phrase, "phrase_commands.log"},
    {"phrase_select", Start::Phrase, "phrase_select.log"},
    {"undo_empty", Start::Phrase, "undo_empty.log"},
    {"phrase_functions", Start::Phrase, "phrase_functions.log"},
    {"phrase_length", Start::Phrase, "phrase_length.log"},
    {"screenshot_menu", Start::Phrase, "screenshot_menu.log"},
    {"file_browse", Start::Phrase, "file_browse.log"},
    {"rack_filter", Start::Phrase, "rack_filter.log"},
    {"mixer_send", Start::Phrase, "mixer_send.log"},
    {"shell_navigation", Start::Phrase, "nav_demo.log"},
    {"song_new_project", Start::Song, nullptr},
    {"chain_edit", Start::Song, "chain_edit.log"},
    {"song_arrangement", Start::Song, "song_arrangement.log"},
    {"song_live", Start::Song, "song_live.log"},
    {"settings_edit", Start::Song, "settings_edit.log"},
    {"instrument_kick", Start::Instrument, nullptr},
    {"instrument_bass", Start::Instrument, "instrument_bass.log"},
    {"instrument_pulse", Start::Instrument, "instrument_pulse.log"},
    {"instrument_midi", Start::Instrument, "instrument_midi.log"},
    {"instrument_name", Start::Instrument, "instrument_name.log"},
    {"instrument_ceph", Start::Instrument, "instrument_ceph.log"},
    {"sample_slices", Start::Instrument, "sample_slices.log"},
    {"sample_slice_edit", Start::Instrument, "sample_slice_edit.log"},
    {"wave_draw", Start::Instrument, "wave_draw.log"},
    {"project_edit", Start::Project, "project_edit.log"},
    {"project_save", Start::Project, "project_save.log"},
    {"project_export", Start::Project, "project_export.log"},
    {"project_name", Start::Project, "project_name.log"},
    {"project_named_save", Start::Project, "project_named_save.log"},
    {"table_edit", Start::Table, "table_edit.log"},
    {"groove_swing", Start::Groove, "groove_swing.log"},
};

// Playback requests are ignored: golden screens are about what is drawn.
struct NullTransport : Transport {
    void playSong(int) override {}
    void playPhrase(int, int) override {}
    void stop() override {}
};

// Project slots in memory: what the Project screen shows without touching the disk.
struct MemoryStore : ProjectStore {
    const engine::Document& doc;
    std::uint64_t clean = 0;
    bool slots[kSlotCount] = {};
    std::string names[kSlotCount];
    int open = -1;
    explicit MemoryStore(const engine::Document& d) : doc(d), clean(d.editsMade()) {}
    StoreResult save(int slot) override
    {
        slots[slot] = true;
        open = slot;
        clean = doc.editsMade();
        const auto& name = doc.song().project.name;
        names[slot].assign(name.begin(), std::find(name.begin(), name.end(), '\0'));
        char text[24];
        std::snprintf(text, sizeof(text), "SAVED TO SLOT %02d", slot);
        return {true, text};
    }
    StoreResult load(int) override { return {false, "NOT IN GOLDEN TESTS"}; }
    std::string samplesFolder() const override { return "/SAMPLES"; }
    bool listFolder(const std::string&, std::vector<FileEntry>& out) const override
    {
        out = {{"DRUMS", true, 0},
               {"LOOPS", true, 0},
               {"BASS 01.WAV", false, 48 * 1024},
               {"PAD_WARM_SLOW_ATTACK_WITH_LONG_TAIL.WAV", false, 3 * 1024 * 1024}};
        return true;
    }
    StoreResult newProject() override { return {false, "NOT IN GOLDEN TESTS"}; }
    // An export that stays at 0:42 once started: the screen's progress, without rendering.
    bool exporting = false;
    StoreResult startExport() override
    {
        exporting = true;
        return {true, "EXPORTING TO EXPORTS/NEW"};
    }
    ExportStatus exportStatus() const override { return {exporting, 42.0, {}, true}; }
    std::string exportFolder() const override { return "EXPORTS/NEW"; }
    bool exists(int slot) const override { return slots[slot]; }
    std::string savedName(int slot) const override { return names[slot]; }
    bool modified() const override { return doc.editsMade() != clean; }
    int currentSlot() const override { return open; }
};

// App settings with fixed device lists: what the Settings screen shows without real devices.
struct MemorySettings : SettingsHost {
    Settings s;
    const Settings& settings() const override { return s; }
    StoreResult apply(const Settings& next) override
    {
        s = next;
        return {true, "SETTINGS SAVED"};
    }
    std::vector<std::string> audioOutputs() const override { return {"Speakers (USB Audio)", "Headphones"}; }
    std::vector<std::string> midiOutputs() const override { return {"loopMIDI Port", "Microsoft GS Wavetable Synth"}; }
    std::vector<std::string> midiInputs() const override { return {"loopMIDI Port"}; }
    AudioInUse audioInUse() const override { return {true, "Speakers (USB Audio)", 256, 48000}; }
    int maxScale() const override { return 4; }
    int currentScale() const override { return 4; }
};

const fs::path kGoldenDir = TRACKER_GOLDEN_DIR;
const fs::path kOutDir = TRACKER_GOLDEN_OUT;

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

std::string readText(const fs::path& p)
{
    std::ifstream f(p, std::ios::binary);
    std::ostringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

std::vector<std::uint8_t> readBytes(const fs::path& p)
{
    std::ifstream f(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}

void writeBytes(const fs::path& p, const std::vector<std::uint8_t>& bytes)
{
    fs::create_directories(p.parent_path());
    std::ofstream f(p, std::ios::binary);
    f.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}

// Same loop as the app: one grammar update and one shell update per frame.
Framebuffer render(const Case& c)
{
    Framebuffer fb;
    if (c.start == Start::LayoutTest) {
        drawLayoutTestScreen(fb);
        return fb;
    }
    InputLog log;
    if (c.log != nullptr) {
        std::string error;
        const bool ok = InputLog::parse(readText(kGoldenDir / c.log), log, error);
        REQUIRE_MESSAGE(ok, c.log, ": ", error);
    }
    engine::Document doc;
    for (const engine::model::EditOp& op : engine::starterProjectEdits(doc.song())) {
        REQUIRE(doc.edit(op));
    }
    doc.clearHistory(); // as in the app: a new project starts with nothing to undo
    engine::SampleLibrary library; // the starter kit, for the Instrument screen's waveform
    const auto kit = engine::makeStarterKit();
    for (std::size_t i = 0; i < kit.size(); ++i) {
        library.assign(static_cast<int>(i), kit[i]);
    }
    NullTransport transport;
    const Telemetry telemetry; // stopped, no audio: deterministic panels
    MemoryStore store(doc);
    MemorySettings settings;
    ScreenContext ctx{doc, transport, telemetry, &library, &store, &settings};
    PadGrammar grammar;
    AppShell shell;
    shell.setScreen(c.start == Start::Song         ? AppShell::Song
                    : c.start == Start::Instrument ? AppShell::Instrument
                    : c.start == Start::Project    ? AppShell::Project
                    : c.start == Start::Table      ? AppShell::Table
                    : c.start == Start::Groove     ? AppShell::Groove
                                                   : AppShell::Phrase);
    const std::uint32_t frames = log.length() > 0 ? log.length() : 1;
    for (std::uint32_t f = 0; f < frames; ++f) {
        const PadBits held = log.at(f);
        shell.update(grammar.update(held), held, ctx);
        if (shell.takeShotRequest() && !shell.shotMenuOpen()) {
            shell.openShotMenu(); // as the app does, once it has captured the frame (decision 0058)
        }
    }
    shell.draw(fb, ctx);
    return fb;
}

} // namespace

TEST_CASE("golden screens match their reference PNGs")
{
    const Palette palette = defaultPalette();

    for (const Case& c : kCases) {
        CAPTURE(c.name);
        const Framebuffer fb = render(c);
        const std::vector<std::uint8_t> png = encodePng(fb, palette, 1);
        REQUIRE_FALSE(png.empty());

        const fs::path golden = kGoldenDir / (std::string(c.name) + ".png");
        const fs::path actual = kOutDir / (std::string(c.name) + ".actual.png");

        if (updating()) {
            writeBytes(golden, png);
            MESSAGE("updated ", golden.string());
            continue;
        }

        if (!fs::exists(golden)) {
            writeBytes(actual, png);
            FAIL_CHECK("no reference image ", golden.string(), "; wrote ", actual.string(),
                       ". Review it, then set TRACKER_UPDATE_GOLDENS=1 to accept.");
            continue;
        }

        const std::vector<std::uint8_t> file = readBytes(golden);
        int w = 0;
        int h = 0;
        int comp = 0;
        stbi_uc* expected = stbi_load_from_memory(file.data(), static_cast<int>(file.size()), &w, &h, &comp, 3);
        REQUIRE_MESSAGE(expected != nullptr, "cannot decode ", golden.string());

        // Compare colours, not file bytes: an encoder change must not break goldens.
        long diffs = 0;
        int firstX = -1;
        int firstY = -1;
        if (w == Framebuffer::kWidth && h == Framebuffer::kHeight) {
            const auto px = fb.pixels();
            for (int y = 0; y < h; ++y) {
                for (int x = 0; x < w; ++x) {
                    const std::size_t i = static_cast<std::size_t>(y) * static_cast<std::size_t>(w) +
                                          static_cast<std::size_t>(x);
                    const std::uint32_t argb = palette.argb[px[i]];
                    const stbi_uc* e = expected + i * 3;
                    if (e[0] != static_cast<stbi_uc>(argb >> 16) || e[1] != static_cast<stbi_uc>(argb >> 8) ||
                        e[2] != static_cast<stbi_uc>(argb)) {
                        if (diffs++ == 0) {
                            firstX = x;
                            firstY = y;
                        }
                    }
                }
            }
        } else {
            diffs = -1;
        }
        stbi_image_free(expected);

        if (diffs != 0) {
            writeBytes(actual, png);
        }
        CHECK_MESSAGE(diffs == 0, c.name, ": ",
                      diffs < 0 ? std::string("reference has the wrong size")
                                : std::to_string(diffs) + " pixel(s) differ, first at (" + std::to_string(firstX) +
                                      "," + std::to_string(firstY) + "); see " + actual.string());
    }
}
