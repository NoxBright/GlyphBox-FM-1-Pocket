#pragma once

// The File screen (DESIGN.md §3.3, decision 0025), above the Phrase screen:
// SELECT+Up from Phrase, SELECT+Down back. Browses folders and WAV files and
// imports a sample into the sample slot of the instrument under the Phrase
// cursor (that instrument becomes a Sample instrument if it was empty).
//   Up/Down          move;  B + Up/Down  a page
//   A                on a folder: open it;  on ..: the folder above;
//                    on a WAV: import it
//   B                the folder above
//   L / R            previous / next instrument as the target
//   START            on a WAV: hear it as it is, before importing (START again stops it);
//                    elsewhere: the song (decision 0065)
// The list is read when the screen opens a folder; A on .. or a folder
// re-reads it.

#include "tracker/ui/shell/screen.hpp"

#include <string>
#include <vector>

namespace tracker::ui {

class FileScreen : public Screen {
public:
    static constexpr int kVisibleRows = 18;

    void handle(const Action& action, ScreenContext& ctx) override;
    void draw(Framebuffer& fb, const ScreenContext& ctx) const override;
    void play(ScreenContext& ctx) override;
    int currentTrack() const override { return track_; }

    // Context from the Instrument screen: the instrument to import for, and the track it plays on.
    void open(int instrument, int track, ScreenContext& ctx);

    const std::string& folder() const noexcept { return folder_; }
    int row() const noexcept { return row_; }
    int instrument() const noexcept { return instrument_; }
    const std::string& message() const noexcept { return message_; }
    void leave() override { message_.clear(); } // also on Undo: "IMPORTED ..." would no longer be true

    // The sample slot an import goes to: the instrument's, or (for an empty
    // instrument) the slot with the instrument's own number.
    int targetSlot(const engine::model::Song& song) const noexcept;

private:
    void enter(const std::string& folder, ScreenContext& ctx);
    bool hasParent() const;
    int count() const noexcept { return static_cast<int>(entries_.size()) + (hasParent() ? 1 : 0); }
    void setRow(int row) noexcept;

    std::string folder_;
    std::vector<FileEntry> entries_;
    bool readable_ = true;
    int row_ = 0;
    int top_ = 0;
    int instrument_ = 0;
    int track_ = 0;
    std::string message_;
    bool messageOk_ = true;
};

} // namespace tracker::ui
