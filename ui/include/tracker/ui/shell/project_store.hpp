#pragma once

// Saving and loading projects, as the screens see it (DESIGN.md §5.6, M1.7).
// The app implements it with project folders on disk; tests use a fake.
// Until the file browser (M2.7), projects live in numbered slots.

#include <string>

namespace tracker::ui {

struct StoreResult {
    bool ok = false;
    std::string message; // one line for the screen, upper case, at most 39 characters
};

class ProjectStore {
public:
    static constexpr int kSlotCount = 100; // 00-99

    virtual ~ProjectStore() = default;

    virtual StoreResult save(int slot) = 0;
    virtual StoreResult load(int slot) = 0;
    virtual StoreResult newProject() = 0;

    virtual bool exists(int slot) const = 0;
    // Edits since the last save, load or new.
    virtual bool modified() const = 0;
    // The slot the open project was loaded from or saved to; -1 if none yet.
    virtual int currentSlot() const = 0;
};

} // namespace tracker::ui
