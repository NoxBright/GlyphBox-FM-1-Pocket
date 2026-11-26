#pragma once

// The open project (M1.7): the document, its samples, and where it lives on
// disk. Implements the screens' ProjectStore with project folders:
//
//   <root>/slot-NN/project.trk   the song (format v1, decision 0017)
//   <root>/slot-NN/samples/      sample files, by the names in the song's slots
//   <exports>/slot-NN/           exports (M4.1): mix.wav and stems; <exports>/new/
//                                for a project not saved to a slot yet. <exports> is
//                                <root>/exports unless setExportRoot() says (decision 0049)
//   <root>/slot-NN/backups/      project-1.trk (the previous save) .. project-5.trk (M4.5)
//   <root>/autosave/run-*/       unsaved work of one run (M4.5, decision 0037):
//                                project.trk and info.txt (its slot, time, and
//                                where each imported sample came from)
//
// Autosave: while there are unsaved edits, the song is written to this run's
// autosave folder at most every interval (default 10 s). Saving, loading or
// starting a new project removes it; so does quitting with nothing unsaved.
// Quitting with unsaved work keeps it, and a crash leaves it: the next run
// offers it through recovery().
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
#include <atomic>
#include <filesystem>
#include <map>
#include <optional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace tracker::app {

class ProjectSession : public ui::ProjectStore {
public:
    ProjectSession(engine::Document& doc, engine::SampleLibrary& library, std::filesystem::path root,
                   int sampleRate = 48000, std::filesystem::path samplesFolder = {});
    // Waits for a running export to finish.
    ~ProjectSession() override;
    ProjectSession(const ProjectSession&) = delete;
    ProjectSession& operator=(const ProjectSession&) = delete;

    ui::StoreResult save(int slot) override;
    ui::StoreResult load(int slot) override;
    ui::StoreResult newProject() override;

    bool exists(int slot) const override;
    // Read from the slot's file, and read again only when the file changes.
    std::string savedName(int slot) const override;
    // The song differs from the one last saved, loaded or started (undoing back to it is not a change),
    // or it is recovered work that has not been saved yet.
    bool modified() const override;
    int currentSlot() const override { return slot_; }

    std::string samplesFolder() const override;
    bool listFolder(const std::string& folder, std::vector<ui::FileEntry>& out) const override;
    ui::StoreResult importSample(const std::string& folder, const std::string& file, int slot) override;
    ui::StoreResult loadAudition(const std::string& folder, const std::string& file) override;

    // Export (M4.1): copies the song and its samples, then renders them on a
    // worker thread into exportPath(). One export at a time.
    ui::StoreResult startExport() override;
    void cancelExport() override { cancel_.store(true); }
    ui::ExportStatus exportStatus() const override;
    std::string exportFolder() const override;
    std::filesystem::path exportPath() const;
    // Blocks until no export is running (tests, and before the app quits).
    void waitForExport();
    // Export format (M5.D5, from the settings): WAV bits (32 float, 24, 16) and whether to write stems.
    void setExportFormat(int bits, bool stems) noexcept
    {
        exportBits_ = bits;
        exportStems_ = stems;
    }
    // Where exports go (decision 0049, from the settings); empty: <root>/exports. Takes
    // effect from the next export.
    void setExportRoot(std::filesystem::path folder) { exportRoot_ = std::move(folder); }
    std::filesystem::path exportRoot() const { return exportRoot_.empty() ? root_ / "exports" : exportRoot_; }

    // BOUNCE (decision 0063): the phrase to a WAV with markers in bounceRoot(), synchronously
    // (a phrase and its tail are seconds of audio, rendered in a fraction of that).
    ui::Bounced bouncePhrase(int track, int phrase) override;
    // Where bounces go: bounces/ beside exports/ in the data folder (set by the app);
    // empty: <root>/bounces.
    void setBounceRoot(std::filesystem::path folder) { bounceRoot_ = std::move(folder); }
    std::filesystem::path bounceRoot() const { return bounceRoot_.empty() ? root_ / "bounces" : bounceRoot_; }

    // Gives every sample slot the audio its current name calls for. Call once
    // per UI frame (after edits): cheap when nothing changed.
    void sync();

    std::filesystem::path folder(int slot) const;
    std::filesystem::path file(int slot) const { return folder(slot) / "project.trk"; }

    // Autosave (M4.5). Interval in seconds, 0 = off.
    void setAutosaveInterval(double seconds) noexcept;
    // Call every UI frame: writes the song if there are new unsaved edits and
    // the last autosave is at least an interval old. True if it wrote.
    bool autosave(std::uint64_t nowNs);
    // Writes now if there is anything unsaved (tests; and quitting).
    bool autosaveNow();
    // A clean exit: keeps unsaved work for the next run, or removes this run's autosave.
    void finish();
    const std::filesystem::path& autosaveFolder() const noexcept { return autosaveDir_; }

    // Demo songs (M5.3): the .trk files in `folder`, in file-name order, named by their project names.
    void setDemoFolder(const std::filesystem::path& folder);
    int demoCount() const override { return static_cast<int>(demos_.size()); }
    std::string demoName(int index) const override;
    ui::StoreResult loadDemo(int index) override;

    ui::Recovery recovery() const override { return recovery_; }
    ui::StoreResult recover() override;
    ui::StoreResult discardRecovery() override;

    // Warnings from the last load (format and samples), for the log.
    const std::vector<std::string>& warnings() const noexcept { return warnings_; }

private:
    struct Cached {
        std::shared_ptr<const engine::SampleData> data;
        std::filesystem::path source; // file to copy into samples/ on save (empty for kit sounds)
    };
    std::shared_ptr<const engine::SampleData> resolve(const std::string& name);
    bool decodeInto(const std::string& name, const std::filesystem::path& file, std::string& error);
    void markClean();
    void scanRecovery();
    void removeOwnAutosave();
    // Keeps `old` (the file a save just replaced) as backup 1, moving the others down.
    void backup(int slot, const std::vector<std::uint8_t>& old);
    // Decodes the song's imported samples: `sources` first, then `samplesDir`.
    void loadSamples(const engine::model::Song& song, const std::map<std::string, std::filesystem::path>& sources,
                     const std::filesystem::path& samplesDir);

    engine::Document& doc_;
    engine::SampleLibrary& library_;
    std::filesystem::path root_;
    std::filesystem::path exportRoot_; // empty: root_/exports
    std::filesystem::path bounceRoot_; // empty: root_/bounces
    int sampleRate_;
    int slot_ = -1;
    std::uint64_t cleanEdits_ = 0;              // editsMade() when the song was last clean
    std::unique_ptr<engine::model::Song> clean_; // the song as last saved, loaded or started
    bool forceModified_ = false;                 // recovered work: unsaved until saved
    mutable std::uint64_t checkedEdits_ = 0;     // editsMade() when modifiedCache_ was worked out
    mutable bool modifiedCache_ = false;
    std::vector<std::string> warnings_;
    std::filesystem::path samplesFolder_;
    std::map<std::string, Cached> cache_;
    // The name each library slot holds; cleared wherever cache_ changes, so a name that now
    // means other audio (another project's kick.wav, a re-imported bounce) is assigned again.
    std::array<std::optional<std::string>, engine::model::kSampleSlots> synced_{}; // none: not known, assign again
    int auditionTurn_ = 0; // which audition slot the next WAV goes into
    struct SavedName {
        std::filesystem::file_time_type time;
        std::uintmax_t size = 0;
        std::string name;
    };
    mutable std::map<int, SavedName> savedNames_; // savedName()'s cache, by slot

    // Autosave.
    std::filesystem::path autosaveDir_;      // this run's folder (created on first write)
    std::filesystem::path recoveryDir_;      // the earlier run's folder offered by recovery_
    ui::Recovery recovery_;
    std::uint64_t autosavedEdits_ = 0;       // editsMade() at the last autosave (or clean point)
    std::uint64_t lastAutosaveNs_ = 0;
    std::uint64_t intervalNs_ = 10'000'000'000ull;

    struct Demo {
        std::filesystem::path file;
        std::string name;
    };
    std::vector<Demo> demos_;

    // The export worker and what it reports.
    int exportBits_ = 32;
    bool exportStems_ = true;
    std::thread worker_;
    std::atomic<bool> running_{false};
    std::atomic<bool> cancel_{false};
    std::atomic<std::uint64_t> exportFrames_{0};
    mutable std::mutex exportMutex_;
    std::string exportMessage_; // guarded by exportMutex_
    bool exportOk_ = true;      // guarded by exportMutex_
};

} // namespace tracker::app
