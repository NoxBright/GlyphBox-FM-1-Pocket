#include "session.hpp"

#include "export_files.hpp"

#include "tracker/engine/io/project_format.hpp"
#include "tracker/engine/io/wav_writer.hpp"
#include "tracker/engine/render/offline.hpp"
#include "tracker/engine/model/edit.hpp"
#include "tracker/engine/sample/starter_kit.hpp"
#include "tracker/platform/files.hpp"
#include "tracker/platform/platform.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fstream>
#include <sstream>
#include <memory>
#include <string_view>
#include <system_error>
#include <utility>

namespace tracker::app {

namespace {

namespace fs = std::filesystem;
using engine::model::Song;

constexpr std::size_t kMessageLength = 39; // the centre panel is 39 cells wide

std::string_view slotName(const engine::model::SampleSlot& s)
{
    const auto end = std::find(s.file.begin(), s.file.end(), '\0');
    return {s.file.data(), static_cast<std::size_t>(end - s.file.begin())};
}

std::string screenText(std::string_view text)
{
    std::string out(text.substr(0, kMessageLength));
    for (char& c : out) {
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    return out;
}

std::string slotLabel(int slot)
{
    char text[8];
    std::snprintf(text, sizeof(text), "%02d", slot);
    return text;
}

std::string hexLabel(int slot)
{
    char text[8];
    std::snprintf(text, sizeof(text), "%02X", slot);
    return text;
}

bool validSlot(int slot) { return slot >= 0 && slot < ui::ProjectStore::kSlotCount; }

fs::path fromUtf8(const std::string& s) { return fs::path(std::u8string(s.begin(), s.end())); }

std::string toUtf8(const fs::path& p) { return platform::pathText(p); }

std::string lower(std::string s)
{
    for (char& c : s) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return s;
}

bool isWav(const fs::path& p) { return lower(toUtf8(p.extension())) == ".wav"; }

// A sample slot holds at most kSampleFileLength - 1 bytes of name. `suffix`
// ("~2", "~3"...) goes before the extension and is never cut off, so every
// suffix gives a different name; a long name is cut short with "~" instead.
std::string fitName(const std::string& name, const std::string& suffix = {})
{
    constexpr std::size_t kMax = engine::model::kSampleFileLength - 1;
    constexpr std::size_t kMaxExt = 16; // longer: not an extension, just part of the name
    std::size_t dot = name.rfind('.');
    if (dot == 0 || (dot != std::string::npos && name.size() - dot > kMaxExt)) {
        dot = std::string::npos;
    }
    const std::string stem = dot == std::string::npos ? name : name.substr(0, dot);
    const std::string ext = dot == std::string::npos ? std::string() : name.substr(dot);
    if (stem.size() + suffix.size() + ext.size() <= kMax) {
        return stem + suffix + ext;
    }
    const std::string mark = suffix.empty() ? std::string("~") : suffix;
    std::size_t cut = kMax - mark.size() - ext.size();
    while (cut > 0 && (static_cast<unsigned char>(stem[cut]) & 0xC0) == 0x80) {
        --cut; // never through the middle of a UTF-8 character
    }
    return stem.substr(0, cut) + mark + ext;
}

// A file's name as a slot name: characters that can't be one plain file name
// on every system (separators, ':', control characters) become '_'.
std::string plainName(const std::string& file)
{
    std::string out = file;
    for (char& ch : out) {
        const auto c = static_cast<unsigned char>(ch);
        if (c < 0x20 || c == 0x7F || ch == '/' || ch == '\\' || ch == ':') {
            ch = '_';
        }
    }
    return out == "." || out == ".." ? std::string("_") : out;
}

constexpr int kBackups = 5;

// Local time formatted with strftime's `format`.
std::string localTime(std::time_t t, const char* format)
{
    std::tm tm{};
#ifdef _WIN32
    localtime_s(&tm, &t);
#else
    localtime_r(&t, &tm);
#endif
    char text[32];
    std::strftime(text, sizeof(text), format, &tm);
    return text;
}

struct AutosaveInfo {
    int slot = -1;
    std::string when;
    std::map<std::string, fs::path> sources;
};

bool readInfo(const fs::path& file, AutosaveInfo& out)
{
    std::ifstream in(file, std::ios::binary);
    std::string line;
    if (!in || !std::getline(in, line) || line != "tracker autosave 1") {
        return false;
    }
    while (std::getline(in, line)) {
        if (line.starts_with("slot ")) {
            out.slot = std::atoi(line.c_str() + 5);
        } else if (line.starts_with("time ")) {
            out.when = line.substr(5);
        } else if (line.starts_with("sample ")) {
            const std::size_t tab = line.find('\t');
            if (tab != std::string::npos) {
                out.sources[line.substr(7, tab - 7)] = fromUtf8(line.substr(tab + 1));
            }
        }
    }
    return true;
}

} // namespace

ProjectSession::ProjectSession(engine::Document& doc, engine::SampleLibrary& library, fs::path root, int sampleRate,
                               fs::path samplesFolder)
    : doc_(doc), library_(library), root_(std::move(root)), sampleRate_(sampleRate),
      clean_(std::make_unique<Song>()), samplesFolder_(std::move(samplesFolder))
{
    markClean();
    autosavedEdits_ = cleanEdits_;
    // This run's autosave folder: named by start time (sortable) and a few clock bits (two runs in one second).
    char stamp[24];
    std::snprintf(stamp, sizeof(stamp), "-%04x", static_cast<unsigned>(platform::nowNs() & 0xFFFF));
    autosaveDir_ = root_ / "autosave" / ("run-" + localTime(std::time(nullptr), "%Y%m%d-%H%M%S") + stamp);
    scanRecovery();
}

ProjectSession::~ProjectSession() { waitForExport(); }

void ProjectSession::markClean()
{
    cleanEdits_ = doc_.editsMade();
    *clean_ = doc_.song();
    forceModified_ = false;
    checkedEdits_ = cleanEdits_;
    modifiedCache_ = false;
}

// Comparing the whole song (under 1 MB) only after an edit keeps this cheap enough for every frame.
bool ProjectSession::modified() const
{
    if (forceModified_) {
        return true;
    }
    const std::uint64_t edits = doc_.editsMade();
    if (edits == cleanEdits_) {
        return false;
    }
    if (edits != checkedEdits_) {
        modifiedCache_ = std::memcmp(&doc_.song(), clean_.get(), sizeof(Song)) != 0;
        checkedEdits_ = edits;
    }
    return modifiedCache_;
}

void ProjectSession::waitForExport()
{
    if (worker_.joinable()) {
        worker_.join();
    }
}

fs::path ProjectSession::exportPath() const
{
    return exportRoot() / (slot_ >= 0 ? "slot-" + slotLabel(slot_) : std::string("new"));
}

std::string ProjectSession::exportFolder() const
{
    // The export root's own name and the project's folder in it: EXPORTS/NEW, GLYPHBOX/SLOT-03.
    std::string name;
    fs::path root = exportRoot();
    if (!root.has_filename()) {
        root = root.parent_path(); // "D:/Mixes/": its name is Mixes
    }
    for (const char8_t c : root.filename().u8string()) {
        const auto b = static_cast<unsigned char>(c);
        name += b >= 0x20 && b < 0x7F ? static_cast<char>(std::toupper(b)) : '?';
    }
    if (name.size() > 24) {
        name = name.substr(0, 23) + "~";
    }
    return name + (slot_ >= 0 ? "/SLOT-" + slotLabel(slot_) : std::string("/NEW"));
}

ui::ExportStatus ProjectSession::exportStatus() const
{
    ui::ExportStatus s;
    s.running = running_.load();
    s.seconds = static_cast<double>(exportFrames_.load()) / sampleRate_;
    const std::lock_guard<std::mutex> lock(exportMutex_);
    s.message = exportMessage_;
    s.ok = exportOk_;
    return s;
}

ui::StoreResult ProjectSession::startExport()
{
    if (running_.load()) {
        return {false, "AN EXPORT IS RUNNING"};
    }
    bool anything = false;
    for (std::uint8_t cell : doc_.song().rows[0].chain) {
        anything = anything || cell != engine::model::kEmpty;
    }
    if (!anything) {
        return {false, "SONG ROW 00 IS EMPTY: NOTHING TO PLAY"};
    }
    waitForExport(); // the last one has finished; collect its thread
    // The worker gets its own copies: editing on goes on while it renders.
    auto song = std::make_shared<engine::model::Song>(doc_.song());
    engine::SampleBank bank{};
    for (int i = 0; i < engine::model::kSampleSlots; ++i) {
        bank[static_cast<std::size_t>(i)] = library_.share(i);
    }
    const fs::path where = exportPath();
    const std::string label = exportFolder();
    const int rate = sampleRate_;
    cancel_.store(false);
    exportFrames_.store(0);
    running_.store(true);
    {
        const std::lock_guard<std::mutex> lock(exportMutex_);
        exportMessage_.clear();
        exportOk_ = true;
    }
    const int bits = exportBits_;
    const bool stems = exportStems_;
    worker_ = std::thread([this, song, bank, where, label, rate, bits, stems] {
        engine::ExportOptions options;
        options.stems = stems;
        const ExportFilesResult r = exportToFolder(*song, bank, rate, where, options, &exportFrames_, &cancel_, bits);
        std::string message;
        if (r.ok) {
            const auto seconds = static_cast<int>(r.report.frames / static_cast<std::uint64_t>(rate));
            message = "EXPORTED " + std::to_string(seconds / 60) + ":" + (seconds % 60 < 10 ? "0" : "") +
                      std::to_string(seconds % 60) + (stems ? " + " + std::to_string(r.files.size() - 1) + " STEMS" : std::string(" MIX")) +
                      (bits == 32 ? "" : bits == 24 ? " 24-BIT" : " 16-BIT");
            std::printf("export: %s (%zu files, %llu frames, song %llu, peak %.3f)\n", platform::pathText(where).c_str(),
                        r.files.size(), static_cast<unsigned long long>(r.report.frames),
                        static_cast<unsigned long long>(r.report.songFrames), static_cast<double>(r.report.peak));
        } else {
            message = r.error == "cancelled" ? std::string("EXPORT STOPPED") : screenText("EXPORT FAILED: " + r.error);
            std::fprintf(stderr, "export: %s\n", r.error.c_str());
        }
        {
            const std::lock_guard<std::mutex> lock(exportMutex_);
            exportMessage_ = message.substr(0, 39);
            exportOk_ = r.ok;
        }
        running_.store(false);
    });
    return {true, "EXPORTING TO " + label};
}

ui::Bounced ProjectSession::bouncePhrase(int track, int phrase)
{
    ui::Bounced out;
    engine::SampleBank bank{};
    for (int i = 0; i < engine::model::kSampleSlots; ++i) {
        bank[static_cast<std::size_t>(i)] = library_.share(i);
    }
    const engine::BounceResult r = engine::bouncePhrase(doc_.song(), bank, sampleRate_, track, phrase);
    if (r.hits.empty() || r.stereo.empty()) {
        out.result = {false, "NOTHING SOUNDED: NOTHING TO BOUNCE"};
        return out;
    }
    std::vector<std::uint8_t> wav = engine::io::encodeWavFloat(r.stereo, 2, sampleRate_);
    engine::io::appendCueChunk(wav, r.hits);

    // <PROJECT>-P05.wav (BOUNCE-P05.wav without a name), -2, -3... if taken.
    std::string base;
    const auto& raw = doc_.song().project.name;
    constexpr char kEnd = 0;
    for (char c : std::string(raw.begin(), std::find(raw.begin(), raw.end(), kEnd))) {
        const auto u = static_cast<unsigned char>(c);
        base += std::isalnum(u) != 0 ? static_cast<char>(std::toupper(u)) : '_';
    }
    if (base.empty()) {
        base = "BOUNCE";
    }
    base += "-P" + hexLabel(phrase);
    const fs::path where = bounceRoot();
    std::error_code ec;
    fs::create_directories(where, ec);
    fs::path file = where / (base + ".wav");
    for (int n = 2; fs::exists(file, ec) && n < 1000; ++n) {
        file = where / (base + "-" + std::to_string(n) + ".wav");
    }
    if (fs::exists(file, ec)) { // all 999 names taken: never over an old bounce (decision 0063)
        out.result = {false, "BOUNCE FAILED: 999 BOUNCES OF P" + hexLabel(phrase) + " ALREADY"};
        return out;
    }
    std::string error;
    if (!platform::writeFileAtomic(file, wav, error)) {
        std::fprintf(stderr, "bounce %s: %s\n", toUtf8(file).c_str(), error.c_str());
        out.result = {false, screenText("BOUNCE FAILED: " + error)};
        return out;
    }
    std::printf("bounce: %s (%zu hits, %zu frames, peak %.3f)\n", toUtf8(file).c_str(), r.hits.size(), r.stereo.size() / 2,
                static_cast<double>(r.peak));
    out.result = {true, "BOUNCED"};
    out.folder = toUtf8(where);
    out.file = toUtf8(file.filename());
    out.hits = static_cast<int>(r.hits.size());
    return out;
}

fs::path ProjectSession::folder(int slot) const { return root_ / ("slot-" + slotLabel(slot)); }

bool ProjectSession::exists(int slot) const
{
    std::error_code ec;
    return validSlot(slot) && fs::is_regular_file(file(slot), ec);
}

std::string ProjectSession::savedName(int slot) const
{
    std::error_code ec;
    const fs::path f = file(slot);
    if (!validSlot(slot) || !fs::is_regular_file(f, ec)) {
        return {};
    }
    const auto time = fs::last_write_time(f, ec);
    const std::uintmax_t size = fs::file_size(f, ec);
    if (const auto it = savedNames_.find(slot); it != savedNames_.end() && it->second.time == time && it->second.size == size) {
        return it->second.name;
    }
    SavedName entry{time, size, {}};
    std::vector<std::uint8_t> bytes;
    std::string error;
    if (platform::readFile(f, bytes, error)) {
        const engine::io::DecodeResult r = engine::io::decodeProject(bytes);
        if (r.song) {
            const auto& raw = r.song->project.name;
            entry.name.assign(raw.begin(), std::find(raw.begin(), raw.end(), '\0'));
        }
    }
    savedNames_[slot] = entry;
    return entry.name;
}

ui::StoreResult ProjectSession::save(int slot)
{
    if (!validSlot(slot)) {
        return {false, "NO SUCH SLOT"};
    }
    const std::vector<std::uint8_t> bytes = engine::io::encodeProject(doc_.song());
    // The file being replaced, read now; it becomes backup 1 only once the save has worked,
    // so a failed save (or many) never rotates the older backups away.
    std::vector<std::uint8_t> old;
    std::string error;
    const bool replacing = exists(slot) && platform::readFile(file(slot), old, error) && old != bytes;
    if (!platform::writeFileAtomic(file(slot), bytes, error)) {
        std::fprintf(stderr, "save %s: %s\n", platform::pathText(file(slot)).c_str(), error.c_str());
        return {false, screenText("SAVE FAILED: " + error)};
    }
    if (replacing) {
        backup(slot, old);
    }
    std::error_code ec;
    const fs::path samples = folder(slot) / "samples";
    fs::create_directories(samples, ec);
    // Every sample the song uses goes into samples/ (kit sounds are made from their names).
    int missing = 0;
    for (const auto& s : doc_.song().samples) {
        const std::string name(slotName(s));
        if (name.empty() || name.starts_with(engine::kKitPrefix)) {
            continue;
        }
        if (!engine::io::isSafeSampleFileName(name)) {
            ++missing; // never written outside samples/
            continue;
        }
        const auto it = cache_.find(name);
        const fs::path dest = samples / fromUtf8(name);
        if (it == cache_.end() || it->second.source.empty()) {
            missing += fs::exists(dest, ec) ? 0 : 1;
            continue;
        }
        if (fs::exists(dest, ec) && fs::equivalent(it->second.source, dest, ec)) {
            continue;
        }
        fs::copy_file(it->second.source, dest, fs::copy_options::overwrite_existing, ec);
        if (ec) {
            std::fprintf(stderr, "save: cannot copy %s: %s\n", name.c_str(), ec.message().c_str());
            ++missing;
        } else {
            it->second.source = dest;
        }
    }
    slot_ = slot;
    markClean();
    removeOwnAutosave();
    if (missing > 0) {
        return {true, "SAVED, " + std::to_string(missing) + (missing == 1 ? " SAMPLE MISSING" : " SAMPLES MISSING")};
    }
    return {true, "SAVED TO SLOT " + slotLabel(slot)};
}

ui::StoreResult ProjectSession::load(int slot)
{
    warnings_.clear();
    if (!exists(slot)) {
        return {false, "SLOT " + slotLabel(slot) + " IS EMPTY"};
    }
    std::vector<std::uint8_t> bytes;
    std::string error;
    if (!platform::readFile(file(slot), bytes, error)) {
        std::fprintf(stderr, "load %s: %s\n", platform::pathText(file(slot)).c_str(), error.c_str());
        return {false, screenText(error)};
    }
    engine::io::DecodeResult r = engine::io::decodeProject(bytes);
    if (!r.song) {
        std::fprintf(stderr, "load %s: %s\n", platform::pathText(file(slot)).c_str(), r.error.c_str());
        return {false, screenText(r.error)};
    }
    warnings_ = std::move(r.warnings);
    // A loaded project starts a fresh sample cache from its own samples/ folder.
    cache_.clear();
    synced_.fill(std::nullopt); // the same names may mean other audio now; an empty slot is emptied
    loadSamples(*r.song, {}, folder(slot) / "samples");
    doc_.replaceSong(*r.song);
    slot_ = slot;
    sync();
    markClean();
    removeOwnAutosave();
    for (const std::string& w : warnings_) {
        std::fprintf(stderr, "load %s: warning: %s\n", platform::pathText(file(slot)).c_str(), w.c_str());
    }
    std::string message = "LOADED SLOT " + slotLabel(slot);
    if (!warnings_.empty()) {
        message += " (" + std::to_string(warnings_.size()) + (warnings_.size() == 1 ? " WARNING)" : " WARNINGS)");
    }
    return {true, message};
}

void ProjectSession::setDemoFolder(const fs::path& folder)
{
    demos_.clear();
    std::error_code ec;
    std::vector<fs::path> files;
    // increment(ec), not ++: a folder that fails mid-listing must not throw.
    for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code e2;
        if (it->is_regular_file(e2) && it->path().extension() == ".trk") {
            files.push_back(it->path());
        }
    }
    std::sort(files.begin(), files.end());
    for (const fs::path& f : files) {
        std::vector<std::uint8_t> bytes;
        std::string error;
        if (!platform::readFile(f, bytes, error)) {
            continue;
        }
        const engine::io::DecodeResult r = engine::io::decodeProject(bytes);
        if (!r.song) {
            std::fprintf(stderr, "demo %s: %s\n", platform::pathText(f).c_str(), r.error.c_str());
            continue;
        }
        const auto& raw = r.song->project.name;
        std::string name(raw.begin(), std::find(raw.begin(), raw.end(), '\0'));
        demos_.push_back({f, name.empty() ? screenText(platform::pathText(f.stem())) : name});
    }
}

std::string ProjectSession::demoName(int index) const
{
    return index >= 0 && index < demoCount() ? demos_[static_cast<std::size_t>(index)].name : std::string();
}

ui::StoreResult ProjectSession::loadDemo(int index)
{
    if (index < 0 || index >= demoCount()) {
        return {false, "NO SUCH DEMO"};
    }
    const Demo& demo = demos_[static_cast<std::size_t>(index)];
    std::vector<std::uint8_t> bytes;
    std::string error;
    if (!platform::readFile(demo.file, bytes, error)) {
        return {false, screenText(error)};
    }
    engine::io::DecodeResult r = engine::io::decodeProject(bytes);
    if (!r.song) {
        return {false, screenText(r.error)};
    }
    // Like a new project: no slot, nothing unsaved; SAVE puts it in a slot of the user's.
    warnings_ = std::move(r.warnings);
    cache_.clear();
    synced_.fill(std::nullopt); // the same names may mean other audio now; an empty slot is emptied
    doc_.replaceSong(*r.song);
    slot_ = -1;
    sync();
    markClean();
    removeOwnAutosave();
    return {true, screenText("DEMO: " + demo.name)};
}

ui::StoreResult ProjectSession::newProject()
{
    warnings_.clear();
    auto song = std::make_unique<Song>();
    for (const engine::model::EditOp& op : engine::starterProjectEdits(*song)) {
        engine::model::apply(*song, op);
    }
    cache_.clear();
    synced_.fill(std::nullopt); // the same names may mean other audio now; an empty slot is emptied
    doc_.replaceSong(*song);
    slot_ = -1;
    sync();
    markClean();
    removeOwnAutosave();
    return {true, "NEW PROJECT"};
}

void ProjectSession::loadSamples(const Song& song, const std::map<std::string, fs::path>& sources, const fs::path& samplesDir)
{
    for (const auto& s : song.samples) {
        const std::string name(slotName(s));
        if (name.empty() || name.starts_with(engine::kKitPrefix) || cache_.count(name) != 0) {
            continue;
        }
        if (!engine::io::isSafeSampleFileName(name)) {
            warnings_.push_back(name + ": not a plain file name");
            continue;
        }
        std::error_code ec;
        fs::path f;
        if (const auto it = sources.find(name); it != sources.end() && fs::exists(it->second, ec)) {
            f = it->second;
        } else if (!samplesDir.empty() && fs::exists(samplesDir / fromUtf8(name), ec)) {
            f = samplesDir / fromUtf8(name);
        } else {
            warnings_.push_back(name + ": missing from samples/");
            continue;
        }
        std::string why;
        if (!decodeInto(name, f, why)) {
            warnings_.push_back(name + ": " + why);
        }
    }
}

// --- Backups and autosave (M4.5, decision 0037) ---------------------------------------

// Before a save replaces a slot's file: the old file becomes backups/project-1.trk
// and older backups move down, five kept. Saving the same song again changes nothing.
void ProjectSession::backup(int slot, const std::vector<std::uint8_t>& old)
{
    std::string error;
    std::error_code ec;
    const fs::path dir = folder(slot) / "backups";
    fs::create_directories(dir, ec);
    const auto name = [&](int i) { return dir / ("project-" + std::to_string(i) + ".trk"); };
    fs::remove(name(kBackups), ec);
    for (int i = kBackups - 1; i >= 1; --i) {
        if (fs::exists(name(i), ec)) {
            fs::rename(name(i), name(i + 1), ec);
        }
    }
    if (!platform::writeFileAtomic(name(1), old, error)) {
        std::fprintf(stderr, "backup %s: %s\n", platform::pathText(name(1)).c_str(), error.c_str());
    }
}

void ProjectSession::setAutosaveInterval(double seconds) noexcept
{
    intervalNs_ = seconds <= 0.0 ? 0 : static_cast<std::uint64_t>(seconds * 1.0e9);
}

bool ProjectSession::autosave(std::uint64_t nowNs)
{
    if (intervalNs_ == 0 || !modified() || doc_.editsMade() == autosavedEdits_) {
        return false;
    }
    if (lastAutosaveNs_ != 0 && nowNs - lastAutosaveNs_ < intervalNs_) {
        return false;
    }
    lastAutosaveNs_ = nowNs;
    return autosaveNow();
}

bool ProjectSession::autosaveNow()
{
    if (!modified()) {
        return false;
    }
    std::error_code ec;
    fs::create_directories(autosaveDir_, ec);
    std::ostringstream info;
    info << "tracker autosave 1\n";
    info << "slot " << slot_ << "\n";
    info << "time " << localTime(std::time(nullptr), "%Y-%m-%d %H:%M") << "\n";
    for (const auto& [name, cached] : cache_) {
        if (!cached.source.empty()) {
            info << "sample " << name << "\t" << toUtf8(cached.source) << "\n";
        }
    }
    const std::string text = info.str();
    std::string error;
    const std::vector<std::uint8_t> bytes = engine::io::encodeProject(doc_.song());
    const std::span<const std::uint8_t> infoBytes(reinterpret_cast<const std::uint8_t*>(text.data()), text.size());
    if (!platform::writeFileAtomic(autosaveDir_ / "project.trk", bytes, error) ||
        !platform::writeFileAtomic(autosaveDir_ / "info.txt", infoBytes, error)) {
        std::fprintf(stderr, "autosave %s: %s\n", platform::pathText(autosaveDir_).c_str(), error.c_str());
        return false;
    }
    autosavedEdits_ = doc_.editsMade();
    return true;
}

void ProjectSession::removeOwnAutosave()
{
    std::error_code ec;
    fs::remove_all(autosaveDir_, ec);
    autosavedEdits_ = doc_.editsMade();
}

void ProjectSession::finish()
{
    if (modified()) {
        autosaveNow(); // kept: the next run offers it
    } else {
        removeOwnAutosave();
    }
}

// The newest autosave folder of another run that holds a song.
void ProjectSession::scanRecovery()
{
    recovery_ = {};
    recoveryDir_.clear();
    std::error_code ec;
    std::vector<fs::path> runs;
    for (fs::directory_iterator it(root_ / "autosave", ec), end; !ec && it != end; it.increment(ec)) {
        // The iterator's own error ends the walk; an entry that cannot be checked is skipped.
        std::error_code entry;
        if (it->is_directory(entry) && it->path() != autosaveDir_ && fs::is_regular_file(it->path() / "project.trk", entry)) {
            runs.push_back(it->path());
        }
    }
    std::sort(runs.begin(), runs.end());
    for (auto it = runs.rbegin(); it != runs.rend(); ++it) {
        AutosaveInfo info;
        if (readInfo(*it / "info.txt", info)) {
            recoveryDir_ = *it;
            recovery_.available = true;
            recovery_.slot = info.slot;
            recovery_.when = info.when;
            return;
        }
    }
}

ui::StoreResult ProjectSession::recover()
{
    if (!recovery_.available) {
        return {false, "NOTHING TO RECOVER"};
    }
    warnings_.clear();
    AutosaveInfo info;
    std::vector<std::uint8_t> bytes;
    std::string error;
    if (!readInfo(recoveryDir_ / "info.txt", info) || !platform::readFile(recoveryDir_ / "project.trk", bytes, error)) {
        return {false, screenText("RECOVERY FAILED: " + (error.empty() ? std::string("NO INFO") : error))};
    }
    engine::io::DecodeResult r = engine::io::decodeProject(bytes);
    if (!r.song) {
        return {false, screenText("RECOVERY FAILED: " + r.error)};
    }
    warnings_ = std::move(r.warnings);
    cache_.clear();
    synced_.fill(std::nullopt); // the same names may mean other audio now; an empty slot is emptied
    loadSamples(*r.song, info.sources, validSlot(info.slot) ? folder(info.slot) / "samples" : fs::path());
    doc_.replaceSong(*r.song);
    slot_ = validSlot(info.slot) ? info.slot : -1;
    sync();
    // Still unsaved, and it stays in its folder, which this run now autosaves into.
    markClean();
    forceModified_ = true;
    std::error_code ec;
    fs::remove_all(autosaveDir_, ec);
    autosaveDir_ = recoveryDir_;
    autosavedEdits_ = doc_.editsMade();
    scanRecovery();
    for (const std::string& w : warnings_) {
        std::fprintf(stderr, "recover: warning: %s\n", w.c_str());
    }
    return {true, warnings_.empty() ? std::string("RECOVERED: SAVE IT TO KEEP IT")
                                    : "RECOVERED (" + std::to_string(warnings_.size()) + " WARNINGS)"};
}

ui::StoreResult ProjectSession::discardRecovery()
{
    if (!recovery_.available) {
        return {false, "NOTHING TO DISCARD"};
    }
    std::error_code ec;
    fs::remove_all(recoveryDir_, ec);
    if (ec) {
        return {false, screenText("DISCARD FAILED: " + ec.message())};
    }
    scanRecovery();
    return {true, "UNSAVED WORK DISCARDED"};
}

bool ProjectSession::decodeInto(const std::string& name, const fs::path& file, std::string& error)
{
    std::vector<std::uint8_t> bytes;
    if (!platform::readFile(file, bytes, error, engine::kMaxWavFileBytes)) {
        return false;
    }
    engine::DecodeResult d = engine::decodeWav(bytes, name);
    if (!d.sample) {
        error = d.error;
        return false;
    }
    cache_[name] = Cached{d.sample, file};
    for (std::optional<std::string>& held : synced_) { // a slot already holding this name gets the new audio
        if (held == name) {
            held.reset();
        }
    }
    return true;
}

// The audio a slot name calls for, or null.
std::shared_ptr<const engine::SampleData> ProjectSession::resolve(const std::string& name)
{
    if (name.empty()) {
        return nullptr;
    }
    if (const auto it = cache_.find(name); it != cache_.end()) {
        return it->second.data;
    }
    if (name.starts_with(engine::kKitPrefix)) {
        auto data = engine::makeKitSound(name, sampleRate_);
        if (data) {
            cache_[name] = Cached{data, {}};
        }
        return data;
    }
    if (slot_ >= 0 && engine::io::isSafeSampleFileName(name)) { // a name typed or pasted in: try the project's samples/ folder
        std::error_code ec;
        const fs::path f = folder(slot_) / "samples" / fromUtf8(name);
        std::string why;
        if (fs::exists(f, ec) && decodeInto(name, f, why)) {
            return cache_[name].data;
        }
    }
    return nullptr;
}

void ProjectSession::sync()
{
    const auto& slots = doc_.song().samples;
    for (int i = 0; i < engine::model::kSampleSlots; ++i) {
        const std::string want(slotName(slots[static_cast<std::size_t>(i)]));
        std::optional<std::string>& have = synced_[static_cast<std::size_t>(i)];
        if (have == want) {
            continue; // nullopt never equals a name, not even "": an emptied slot is assigned too
        }
        if (!library_.assign(i, resolve(want))) {
            library_.collect(); // too many swaps in flight: this slot catches up next frame
            continue;
        }
        have = want;
    }
}

std::string ProjectSession::samplesFolder() const { return toUtf8(samplesFolder_); }

bool ProjectSession::listFolder(const std::string& folder, std::vector<ui::FileEntry>& out) const
{
    out.clear();
    std::error_code ec;
    fs::directory_iterator it(fromUtf8(folder), fs::directory_options::skip_permission_denied, ec);
    if (ec) {
        return false;
    }
    constexpr std::size_t kMaxEntries = 2000;
    // increment(ec), not ++: a folder that fails mid-listing (a drive pulled, rights
    // changed) ends the list instead of throwing.
    for (const fs::directory_iterator end; !ec && it != end; it.increment(ec)) {
        const fs::directory_entry& e = *it;
        if (out.size() >= kMaxEntries) {
            break;
        }
        std::error_code e2;
        const std::string name = toUtf8(e.path().filename());
        if (name.empty() || name[0] == '.' || name[0] == '$') {
            continue; // hidden and system entries
        }
        if (e.is_directory(e2)) {
            out.push_back({name, true, 0});
        } else if (e.is_regular_file(e2) && isWav(e.path())) {
            out.push_back({name, false, e.file_size(e2)});
        }
    }
    std::sort(out.begin(), out.end(), [](const ui::FileEntry& a, const ui::FileEntry& b) {
        if (a.folder != b.folder) {
            return a.folder;
        }
        return lower(a.name) < lower(b.name);
    });
    return true;
}

ui::StoreResult ProjectSession::loadAudition(const std::string& folder, const std::string& file)
{
    const fs::path source = fromUtf8(folder) / fromUtf8(file);
    std::vector<std::uint8_t> bytes;
    std::string error;
    if (!platform::readFile(source, bytes, error, engine::kMaxWavFileBytes)) {
        return {false, screenText("CANNOT PLAY: " + error)};
    }
    engine::DecodeResult d = engine::decodeWav(bytes, file);
    if (!d.sample) {
        return {false, screenText("CANNOT PLAY: " + d.error)};
    }
    library_.collect(); // the audition before last, if the engine has let it go
    // The other audition slot: the one playing now fades out instead of being cut.
    const int slot = engine::kAuditionSlot + auditionTurn_;
    if (!library_.assign(slot, d.sample)) {
        return {false, "BUSY: TRY AGAIN"};
    }
    auditionTurn_ = (auditionTurn_ + 1) % engine::kAuditionSlots;
    const std::uint32_t seconds = d.sample->frames / static_cast<std::uint32_t>(std::max(1, d.sample->sampleRate));
    return {true, screenText("PLAYING " + plainName(file) + " " + std::to_string(seconds / 60) + ":" +
                             (seconds % 60 < 10 ? "0" : "") + std::to_string(seconds % 60))};
}

ui::StoreResult ProjectSession::importSample(const std::string& folder, const std::string& file, int slot)
{
    if (slot < 0 || slot >= engine::model::kSampleSlots) {
        return {false, "NO SUCH SAMPLE SLOT"};
    }
    const fs::path source = fromUtf8(folder) / fromUtf8(file);

    // The slot's name: the file name, made unique if another file already uses it.
    // Each suffix gives a new name, and the cache is finite, so this ends.
    const std::string base = plainName(file);
    std::string name = fitName(base);
    for (int n = 2;; ++n) {
        const auto it = cache_.find(name);
        std::error_code ec;
        if (it == cache_.end() || (!it->second.source.empty() && fs::equivalent(it->second.source, source, ec))) {
            break;
        }
        name = fitName(base, "~" + std::to_string(n));
    }
    std::string error;
    if (!decodeInto(name, source, error)) {
        std::fprintf(stderr, "import %s: %s\n", toUtf8(source).c_str(), error.c_str());
        return {false, screenText("CANNOT IMPORT: " + error)};
    }
    for (const engine::model::EditOp& op : engine::model::setSampleFile(doc_.song(), slot, name)) {
        doc_.edit(op);
    }
    sync();
    return {true, screenText("IMPORTED " + name + " TO SLOT " + hexLabel(slot))};
}

} // namespace tracker::app
