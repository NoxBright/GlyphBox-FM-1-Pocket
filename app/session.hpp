#pragma once

// The open project (M1.7): the document, its samples, and where it lives on
// disk. Implements the screens' ProjectStore with project folders:
//
//   <root>/slot-NN/project.trk   the song (format v1, decision 0017)
//   <root>/slot-NN/samples/      sample files, by the names in the song's slots
//
// Slots named "KIT:<NAME>" are regenerated from the name, never stored.
// Other sample files are looked up in samples/; reading them arrives with
// sample import (M2.7), until then they load as empty slots with a warning.
// UI thread only.

#include "tracker/engine/document.hpp"
#include "tracker/engine/sample/sample_library.hpp"
#include "tracker/ui/shell/project_store.hpp"

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace tracker::app {

class ProjectSession : public ui::ProjectStore {
public:
    ProjectSession(engine::Document& doc, engine::SampleLibrary& library, std::filesystem::path root,
                   int sampleRate = 48000);

    ui::StoreResult save(int slot) override;
    ui::StoreResult load(int slot) override;
    ui::StoreResult newProject() override;

    bool exists(int slot) const override;
    bool modified() const override { return doc_.editsMade() != cleanEdits_; }
    int currentSlot() const override { return slot_; }

    std::filesystem::path folder(int slot) const;
    std::filesystem::path file(int slot) const { return folder(slot) / "project.trk"; }

    // Warnings from the last load (format and samples), for the log.
    const std::vector<std::string>& warnings() const noexcept { return warnings_; }

private:
    void syncSamples(const engine::model::Song& target);
    void markClean() noexcept { cleanEdits_ = doc_.editsMade(); }

    engine::Document& doc_;
    engine::SampleLibrary& library_;
    std::filesystem::path root_;
    int sampleRate_;
    int slot_ = -1;
    std::uint64_t cleanEdits_ = 0;
    std::vector<std::string> warnings_;
};

} // namespace tracker::app
