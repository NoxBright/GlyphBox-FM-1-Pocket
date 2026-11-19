#pragma once

// The open project (M1.7): the document, its samples, and where it lives on
// disk. Implements the screens' ProjectStore with project folders:
//
//   <root>/slot-NN/project.trk   the song (format v1, decision 0017)
//   <root>/slot-NN/samples/      sample files, by the names in the song's slots
//
// Sample audio follows the song's sample slot names (decision 0025): sync()
// gives every slot the audio its name calls for, from a cache of decoded
// samples, so undo and redo of an import stay consistent.
//   "KIT:<NAME>"  regenerated from the name, never stored
//   other names   imported files (cached with their source path) or, after a
//                 load, files in the project's samples/ folder
// Saving copies each used sample into samples/. UI thread only.

#include "tracker/engine/document.hpp"
#include "tracker/engine/sample/sample_library.hpp"
#include "tracker/ui/shell/project_store.hpp"

#include <cstdint>
#include <array>
#include <filesystem>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace tracker::app {

class ProjectSession : public ui::ProjectStore {
public:
    ProjectSession(engine::Document& doc, engine::SampleLibrary& library, std::filesystem::path root,
                   int sampleRate = 48000, std::filesystem::path samplesFolder = {});

    ui::StoreResult save(int slot) override;
    ui::StoreResult load(int slot) override;
    ui::StoreResult newProject() override;

    bool exists(int slot) const override;
    bool modified() const override { return doc_.editsMade() != cleanEdits_; }
    int currentSlot() const override { return slot_; }

    std::string samplesFolder() const override;
    bool listFolder(const std::string& folder, std::vector<ui::FileEntry>& out) const override;
    ui::StoreResult importSample(const std::string& folder, const std::string& file, int slot) override;

    // Gives every sample slot the audio its current name calls for. Call once
    // per UI frame (after edits): cheap when nothing changed.
    void sync();

    std::filesystem::path folder(int slot) const;
    std::filesystem::path file(int slot) const { return folder(slot) / "project.trk"; }

    // Warnings from the last load (format and samples), for the log.
    const std::vector<std::string>& warnings() const noexcept { return warnings_; }

private:
    struct Cached {
        std::shared_ptr<const engine::SampleData> data;
        std::filesystem::path source; // file to copy into samples/ on save (empty for kit sounds)
    };
    std::shared_ptr<const engine::SampleData> resolve(const std::string& name);
    bool decodeInto(const std::string& name, const std::filesystem::path& file, std::string& error);
    void markClean() noexcept { cleanEdits_ = doc_.editsMade(); }

    engine::Document& doc_;
    engine::SampleLibrary& library_;
    std::filesystem::path root_;
    int sampleRate_;
    int slot_ = -1;
    std::uint64_t cleanEdits_ = 0;
    std::vector<std::string> warnings_;
    std::filesystem::path samplesFolder_;
    std::map<std::string, Cached> cache_;
    std::array<std::string, engine::model::kSampleSlots> synced_{}; // the name each library slot holds
};

} // namespace tracker::app
