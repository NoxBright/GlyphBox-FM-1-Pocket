#include "session.hpp"

#include "tracker/engine/io/project_format.hpp"
#include "tracker/engine/sample/starter_kit.hpp"
#include "tracker/platform/files.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <memory>
#include <string_view>
#include <system_error>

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

} // namespace

ProjectSession::ProjectSession(engine::Document& doc, engine::SampleLibrary& library, fs::path root, int sampleRate)
    : doc_(doc), library_(library), root_(std::move(root)), sampleRate_(sampleRate)
{
    markClean();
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
    fs::create_directories(folder(slot) / "samples", ec); // where imported samples will go (M2.7)
    slot_ = slot;
    markClean();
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
    const fs::path samples = folder(slot) / "samples";
    for (const auto& s : r.song->samples) {
        const std::string_view name = slotName(s);
        if (name.empty() || name.starts_with(engine::kKitPrefix)) {
            continue;
        }
        std::error_code ec;
        warnings_.push_back(std::string(name) + (fs::exists(samples / std::string(name), ec)
                                                     ? ": sample import arrives in M2.7"
                                                     : ": missing from samples/"));
    }
    syncSamples(*r.song);
    doc_.replaceSong(*r.song);
    slot_ = slot;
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
    syncSamples(*song);
    doc_.replaceSong(*song);
    slot_ = -1;
    markClean();
    return {true, "NEW PROJECT"};
}

// Gives every sample slot the audio its new name calls for. Slots whose name
// does not change keep their audio (no needless regeneration or engine traffic).
void ProjectSession::syncSamples(const Song& target)
{
    const Song& current = doc_.song();
    for (int i = 0; i < engine::model::kSampleSlots; ++i) {
        const std::string_view want = slotName(target.samples[static_cast<std::size_t>(i)]);
        const std::string_view have = slotName(current.samples[static_cast<std::size_t>(i)]);
        if (want == have && (want.empty() || library_.get(i) != nullptr)) {
            continue;
        }
        std::shared_ptr<const engine::SampleData> data;
        if (want.starts_with(engine::kKitPrefix)) {
            data = engine::makeKitSound(want, sampleRate_);
            if (!data) {
                warnings_.push_back(std::string(want) + ": not a starter kit sound");
            }
        }
        if (data == nullptr && library_.get(i) == nullptr) {
            continue;
        }
        if (!library_.assign(i, std::move(data))) {
            library_.collect();
            warnings_.push_back("sample slot " + hexLabel(i) + " is busy; reload to retry");
        }
    }
}

} // namespace tracker::app
