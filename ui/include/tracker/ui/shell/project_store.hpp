#pragma once

// Saving and loading projects, as the screens see it (DESIGN.md §5.6, M1.7).
// The app implements it with project folders on disk; tests use a fake.
// Until the file browser (M2.7), projects live in numbered slots.

#include <cstdint>
#include <string>
#include <vector>

namespace tracker::ui {

struct StoreResult {
    bool ok = false;
    std::string message; // one line for the screen, upper case, at most 39 characters
};

// One line of the File screen (M2.7).
struct FileEntry {
    std::string name;   // UTF-8
    bool folder = false;
    std::uint64_t bytes = 0;
};

// An export running in the background (M4.1).
struct ExportStatus {
    bool running = false;
    double seconds = 0.0;  // of audio written so far
    std::string message;   // the last export's result, for the screen ("" before the first)
    bool ok = true;
};

// A phrase bounced to a WAV file (decision 0063), ready to import.
struct Bounced {
    StoreResult result;
    std::string folder; // UTF-8, as importSample() takes it
    std::string file;
    int hits = 0;       // markers written: one per step that starts a note
};

// Unsaved work from an earlier run that ended without saving it (M4.5).
struct Recovery {
    bool available = false;
    int slot = -1;     // the slot it was loaded from or saved to, -1 if none
    std::string when;  // local time of its last autosave, "2026-11-21 14:02"
};

class ProjectStore {
public:
    static constexpr int kSlotCount = 100; // 00-99

    virtual ~ProjectStore() = default;

    virtual StoreResult save(int slot) = 0;
    virtual StoreResult load(int slot) = 0;
    virtual StoreResult newProject() = 0;

    virtual bool exists(int slot) const = 0;
    // The name of the project saved in a slot ("" for none, or no name).
    virtual std::string savedName(int /*slot*/) const { return {}; }
    // Edits since the last save, load or new.
    virtual bool modified() const = 0;
    // The slot the open project was loaded from or saved to; -1 if none yet.
    virtual int currentSlot() const = 0;

    // Sample import (M2.7). Folders are UTF-8 paths.
    // Where the File screen opens.
    virtual std::string samplesFolder() const { return {}; }
    // Sub-folders first, then WAV files, each sorted by name. False if unreadable.
    virtual bool listFolder(const std::string& /*folder*/, std::vector<FileEntry>& /*out*/) const { return false; }
    // Decodes `file` in `folder` and puts it in sample slot `slot` (the slot is
    // renamed through the document, so undo covers it). The file is copied into
    // the project's samples/ folder when the project is saved.
    virtual StoreResult importSample(const std::string& /*folder*/, const std::string& /*file*/, int /*slot*/)
    {
        return {false, "NO STORAGE"};
    }

    // BOUNCE (decision 0063): renders phrase `phrase` once on `track` (its rack, the shared
    // delay and reverb, the master) and its tail into a new WAV file in the bounces folder,
    // with a marker at each step that starts a note. The song is not changed.
    virtual Bounced bouncePhrase(int /*track*/, int /*phrase*/) { return {{false, "NO STORAGE"}, {}, {}, 0}; }

    // Audition (decision 0065): decodes `file` in `folder` into the engine's audition slot, for
    // Transport::auditionSample(). The song is not changed.
    virtual StoreResult loadAudition(const std::string& /*folder*/, const std::string& /*file*/)
    {
        return {false, "NO STORAGE"};
    }

    // Export (M4.1): the song once from row 00, as a mix and stems, in the
    // background. startExport() returns at once; exportStatus() reports.
    virtual StoreResult startExport() { return {false, "NO STORAGE"}; }
    virtual void cancelExport() {}
    virtual ExportStatus exportStatus() const { return {}; }
    // Where exports of the open project go, for the screen (upper case).
    virtual std::string exportFolder() const { return {}; }

    // Demo songs shipped with the app (M5.3). loadDemo() opens one as a new,
    // unsaved project without a slot, so the demo itself is never overwritten.
    virtual int demoCount() const { return 0; }
    virtual std::string demoName(int /*index*/) const { return {}; }
    virtual StoreResult loadDemo(int /*index*/) { return {false, "NO DEMOS"}; }

    // Autosave (M4.5): the newest unsaved work left by an earlier run.
    virtual Recovery recovery() const { return {}; }
    // Opens it as the current project (still unsaved), or throws it away.
    virtual StoreResult recover() { return {false, "NO STORAGE"}; }
    virtual StoreResult discardRecovery() { return {false, "NO STORAGE"}; }
};

} // namespace tracker::ui
