#include "session.hpp"

#include "export_files.hpp"

#include "tracker/engine/io/project_format.hpp"
#include "tracker/engine/model/edit.hpp"
#include "tracker/engine/sample/starter_kit.hpp"
#include "tracker/platform/files.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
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

std::string toUtf8(const fs::path& p)
{
    const std::u8string u = p.u8string();
    return std::string(u.begin(), u.end());
}

std::string lower(std::string s)
{
    for (char& c : s) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return s;
}

bool isWav(const fs::path& p) { return lower(toUtf8(p.extension())) == ".wav"; }

// A sample slot holds at most kSampleFileLength - 1 bytes of name.
std::string fitName(const std::string& name)
{
    constexpr std::size_t kMax = engine::model::kSampleFileLength - 1;
    if (name.size() <= kMax) {
        return name;
    }
    const std::size_t dot = name.rfind('.');
    const std::string ext = dot == std::string::npos ? std::string() : name.substr(dot);
    return name.substr(0, kMax - ext.size() - 1) + "~" + ext;
}

} // namespace

ProjectSession::ProjectSession(engine::Document& doc, engine::SampleLibrary& library, fs::path root, int sampleRate,
                               fs::path samplesFolder)
    : doc_(doc), library_(library), root_(std::move(root)), sampleRate_(sampleRate),
      samplesFolder_(std::move(samplesFolder))
{
    markClean();
}

ProjectSession::~ProjectSession() { waitForExport(); }

void ProjectSession::waitForExport()
{
    if (worker_.joinable()) {
        worker_.join();
    }
}

fs::path ProjectSession::exportPath() const
{
    return root_ / "exports" / (slot_ >= 0 ? "slot-" + slotLabel(slot_) : std::string("new"));
}

std::string ProjectSession::exportFolder() const
{
    return slot_ >= 0 ? "EXPORTS/SLOT-" + slotLabel(slot_) : std::string("EXPORTS/NEW");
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
    worker_ = std::thread([this, song, bank, where, label, rate] {
        engine::ExportOptions options;
        options.stems = true;
        const ExportFilesResult r = exportToFolder(*song, bank, rate, where, options, &exportFrames_, &cancel_);
        std::string message;
        if (r.ok) {
            const auto seconds = static_cast<int>(r.report.frames / static_cast<std::uint64_t>(rate));
            message = "EXPORTED " + std::to_string(seconds / 60) + ":" + (seconds % 60 < 10 ? "0" : "") +
                      std::to_string(seconds % 60) + " + " + std::to_string(r.files.size() - 1) + " STEMS";
            std::printf("export: %s (%zu files, %llu frames, song %llu, peak %.3f)\n", where.string().c_str(),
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

fs::path ProjectSession::folder(int slot) const { return root_ / ("slot-" + slotLabel(slot)); }

bool ProjectSession::exists(int slot) const
{
    std::error_code ec;
    return validSlot(slot) && fs::is_regular_file(file(slot), ec);
}

ui::StoreResult ProjectSession::save(int slot)
{
    if (!validSlot(slot)) {
        return {false, "NO SUCH SLOT"};
    }
    const std::vector<std::uint8_t> bytes = engine::io::encodeProject(doc_.song());
    std::string error;
    if (!platform::writeFileAtomic(file(slot), bytes, error)) {
        std::fprintf(stderr, "save %s: %s\n", file(slot).string().c_str(), error.c_str());
        return {false, screenText("SAVE FAILED: " + error)};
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
        std::fprintf(stderr, "load %s: %s\n", file(slot).string().c_str(), error.c_str());
        return {false, screenText(error)};
    }
    engine::io::DecodeResult r = engine::io::decodeProject(bytes);
    if (!r.song) {
        std::fprintf(stderr, "load %s: %s\n", file(slot).string().c_str(), r.error.c_str());
        return {false, screenText(r.error)};
    }
    warnings_ = std::move(r.warnings);
    // A loaded project starts a fresh sample cache from its own samples/ folder.
    cache_.clear();
    const fs::path samples = folder(slot) / "samples";
    for (const auto& s : r.song->samples) {
        const std::string name(slotName(s));
        if (name.empty() || name.starts_with(engine::kKitPrefix) || cache_.count(name) != 0) {
            continue;
        }
        std::error_code ec;
        const fs::path f = samples / fromUtf8(name);
        if (!fs::exists(f, ec)) {
            warnings_.push_back(name + ": missing from samples/");
            continue;
        }
        std::string why;
        if (!decodeInto(name, f, why)) {
            warnings_.push_back(name + ": " + why);
        }
    }
    doc_.replaceSong(*r.song);
    slot_ = slot;
    sync();
    markClean();
    for (const std::string& w : warnings_) {
        std::fprintf(stderr, "load %s: warning: %s\n", file(slot).string().c_str(), w.c_str());
    }
    std::string message = "LOADED SLOT " + slotLabel(slot);
    if (!warnings_.empty()) {
        message += " (" + std::to_string(warnings_.size()) + (warnings_.size() == 1 ? " WARNING)" : " WARNINGS)");
    }
    return {true, message};
}

ui::StoreResult ProjectSession::newProject()
{
    warnings_.clear();
    auto song = std::make_unique<Song>();
    for (const engine::model::EditOp& op : engine::starterProjectEdits(*song)) {
        engine::model::apply(*song, op);
    }
    cache_.clear();
    doc_.replaceSong(*song);
    slot_ = -1;
    sync();
    markClean();
    return {true, "NEW PROJECT"};
}

bool ProjectSession::decodeInto(const std::string& name, const fs::path& file, std::string& error)
{
    std::vector<std::uint8_t> bytes;
    if (!platform::readFile(file, bytes, error)) {
        return false;
    }
    engine::DecodeResult d = engine::decodeWav(bytes, name);
    if (!d.sample) {
        error = d.error;
        return false;
    }
    cache_[name] = Cached{d.sample, file};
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
    if (slot_ >= 0) { // a name typed or pasted in: try the project's samples/ folder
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
        std::string& have = synced_[static_cast<std::size_t>(i)];
        if (want == have) {
            continue;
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
    for (const fs::directory_entry& e : it) {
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

ui::StoreResult ProjectSession::importSample(const std::string& folder, const std::string& file, int slot)
{
    if (slot < 0 || slot >= engine::model::kSampleSlots) {
        return {false, "NO SUCH SAMPLE SLOT"};
    }
    const fs::path source = fromUtf8(folder) / fromUtf8(file);

    // The slot's name: the file name, made unique if another file already uses it.
    const std::string base = fitName(file);
    std::string name = base;
    for (int n = 2;; ++n) {
        const auto it = cache_.find(name);
        std::error_code ec;
        if (it == cache_.end() || (!it->second.source.empty() && fs::equivalent(it->second.source, source, ec))) {
            break;
        }
        const std::size_t dot = base.rfind('.');
        const std::string suffix = "~" + std::to_string(n);
        name = fitName(dot == std::string::npos ? base + suffix : base.substr(0, dot) + suffix + base.substr(dot));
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
