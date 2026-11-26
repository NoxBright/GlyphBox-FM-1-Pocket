#include "tracker/ui/screens/file_screen.hpp"

#include "tracker/engine/clamp.hpp"
#include "tracker/engine/model/edit.hpp"
#include "tracker/engine/sample/sample_params.hpp"
#include "tracker/ui/font.hpp"
#include "tracker/ui/layout.hpp"
#include "tracker/ui/sample_kit.hpp"
#include "tracker/ui/screens/screen_util.hpp"
#include "tracker/ui/text.hpp"

#include <algorithm>
#include <cstdio>
#include <filesystem>

namespace tracker::ui {

namespace {

using namespace layout;
using namespace engine::model;

constexpr int kFirstRow = 2;
constexpr int kNameCol = 2;
constexpr int kNameWidth = 28;
constexpr int kDecodeRow = kRows - 1;

// Folder paths are UTF-8 strings; std::filesystem only joins and splits them here (no OS calls).
std::filesystem::path pathOf(const std::string& s) { return std::filesystem::path(std::u8string(s.begin(), s.end())); }

std::string textOf(const std::filesystem::path& p)
{
    const std::u8string u = p.u8string();
    return std::string(u.begin(), u.end());
}

std::string parentOf(const std::string& folder) { return textOf(pathOf(folder).parent_path()); }

// The last part of a path, for the title (at most `width` characters).
std::string tail(const std::string& path, std::size_t width)
{
    return path.size() <= width ? path : "..." + path.substr(path.size() - (width - 3));
}

std::string sizeText(std::uint64_t bytes)
{
    char b[16];
    if (bytes < 1024 * 1024) {
        std::snprintf(b, sizeof(b), "%lluK", static_cast<unsigned long long>((bytes + 1023) / 1024));
    } else {
        std::snprintf(b, sizeof(b), "%lluM", static_cast<unsigned long long>((bytes + (1 << 19)) >> 20));
    }
    return b;
}

} // namespace

int FileScreen::targetSlot(const Song& song) const noexcept
{
    const Instrument& inst = song.instruments[static_cast<std::size_t>(instrument_)];
    if (inst.type == InstrumentType::Sample) {
        return std::min<int>(engine::readSampleParams(inst).sampleSlot, kSampleSlots - 1);
    }
    return std::min(instrument_, kSampleSlots - 1);
}

bool FileScreen::hasParent() const
{
    if (folder_.empty()) {
        return false;
    }
    const std::string parent = parentOf(folder_);
    return !parent.empty() && parent != folder_;
}

void FileScreen::setRow(int row) noexcept
{
    row_ = engine::clampTo(row, 0, count() - 1);
    if (row_ < top_) {
        top_ = row_;
    } else if (row_ >= top_ + kVisibleRows) {
        top_ = row_ - kVisibleRows + 1;
    }
}

void FileScreen::enter(const std::string& folder, ScreenContext& ctx)
{
    folder_ = folder;
    entries_.clear();
    readable_ = ctx.store != nullptr && ctx.store->listFolder(folder_, entries_);
    row_ = 0;
    top_ = 0;
}

void FileScreen::open(int instrument, int track, ScreenContext& ctx)
{
    instrument_ = std::clamp(instrument, 0, kInstrumentCount - 1);
    track_ = std::clamp(track, 0, kTrackCount - 1);
    if (folder_.empty() && ctx.store != nullptr) {
        enter(ctx.store->samplesFolder(), ctx);
    }
}

// START on a WAV plays it as it is, on the instrument's track, before it is imported
// (decision 0065); anywhere else in the list, the song.
void FileScreen::play(ScreenContext& ctx)
{
    const int index = row_ - (hasParent() ? 1 : 0);
    if (ctx.store == nullptr || index < 0 || index >= static_cast<int>(entries_.size()) ||
        entries_[static_cast<std::size_t>(index)].folder) {
        ctx.transport.playSong(0);
        return;
    }
    const StoreResult r = ctx.store->loadAudition(folder_, entries_[static_cast<std::size_t>(index)].name);
    message_ = r.message;
    messageOk_ = r.ok;
    if (r.ok) {
        ctx.transport.auditionSample(track_);
    }
}

void FileScreen::handle(const Action& a, ScreenContext& ctx)
{
    message_.clear();
    const int parentRows = hasParent() ? 1 : 0;
    switch (a.type) {
    case ActionType::Move:
        if (a.dir == Direction::Up) {
            setRow(row_ - 1);
        } else if (a.dir == Direction::Down) {
            setRow(row_ + 1);
        }
        break;
    case ActionType::PageJump:
        if (a.dir == Direction::Up) {
            setRow(row_ - kVisibleRows);
        } else if (a.dir == Direction::Down) {
            setRow(row_ + kVisibleRows);
        }
        break;
    case ActionType::PrevItem: instrument_ = std::max(0, instrument_ - 1); break;
    case ActionType::NextItem: instrument_ = std::min(kInstrumentCount - 1, instrument_ + 1); break;
    case ActionType::Back:
        if (hasParent()) {
            enter(parentOf(folder_), ctx);
        }
        break;
    case ActionType::Confirm: {
        if (ctx.store == nullptr) {
            break;
        }
        if (parentRows == 1 && row_ == 0) {
            enter(parentOf(folder_), ctx);
            break;
        }
        const int index = row_ - parentRows;
        if (index < 0 || index >= static_cast<int>(entries_.size())) {
            break;
        }
        const FileEntry e = entries_[static_cast<std::size_t>(index)];
        if (e.folder) {
            enter(textOf(pathOf(folder_) / pathOf(e.name)), ctx);
            break;
        }
        // Import: the instrument plays the slot (an empty instrument becomes a Sample instrument).
        const int slot = targetSlot(ctx.doc.song());
        const Instrument& was = ctx.doc.song().instruments[static_cast<std::size_t>(instrument_)];
        const bool unsliced = was.type != InstrumentType::Sample || engine::readSampleParams(was).slices < 2;
        const StoreResult r = ctx.store->importSample(folder_, e.name, slot);
        message_ = r.message;
        messageOk_ = r.ok;
        const Instrument& now = ctx.doc.song().instruments[static_cast<std::size_t>(instrument_)];
        if (r.ok && now.type != InstrumentType::Sample) {
            // Named after the file (upper case, as the font shows it).
            std::string name = textOf(pathOf(e.name).stem());
            for (char& c : name) {
                c = static_cast<char>(c >= 'a' && c <= 'z' ? c - 32 : c);
            }
            if (now.type == InstrumentType::None) {
                const Instrument inst = engine::makeSampleInstrument(static_cast<std::uint8_t>(slot), name);
                ctx.doc.edit(setInstrument(ctx.doc.song(), instrument_, inst));
            } else {
                // A chip or MIDI instrument becomes a Sample one like a TYPE change: its own
                // settings wait in their bytes, and it keeps its name if it has one.
                Instrument made = now;
                made.type = InstrumentType::Sample;
                bool fresh = true;
                for (int b = 0; b <= engine::sample_param::kResampler; ++b) {
                    fresh = fresh && made.params[static_cast<std::size_t>(b)] == 0;
                }
                engine::SampleParams sp = fresh ? engine::SampleParams{} : engine::readSampleParams(made);
                sp.sampleSlot = static_cast<std::uint8_t>(slot);
                engine::writeSampleParams(made, sp);
                if (screen_util::fixedText(made.name).empty()) {
                    std::copy_n(name.begin(), std::min(name.size(), made.name.size()), made.name.begin());
                }
                ctx.doc.edit(setInstrument(ctx.doc.song(), instrument_, made));
            }
        }
        // A file with markers (cue points) is sliced at them, unless the instrument was already sliced (decision 0063).
        if (r.ok && unsliced) {
            const int slices = sliceAtMarkers(ctx, instrument_, slot);
            if (slices >= 2) {
                message_ = "IMPORTED, " + std::to_string(slices) + " SLICES AT ITS MARKERS";
            } else if (slices == 1) {
                message_ = "IMPORTED, START AT ITS MARKER";
            }
        }
        break;
    }
    default: break;
    }
}

void FileScreen::draw(Framebuffer& fb, const ScreenContext& ctx) const
{
    const Song& song = ctx.doc.song();
    drawTextAt(fb, 0, 0, "FILE", Colour::Title);
    drawTextAt(fb, 5, 0, tail(folder_, 34), Colour::Name);

    if (ctx.store == nullptr) {
        drawTextAt(fb, 0, kFirstRow, "NO STORAGE", Colour::Warn);
    } else if (!readable_) {
        drawTextAt(fb, 0, kFirstRow, "THIS FOLDER CANNOT BE READ", Colour::Warn);
    }

    const bool parent = hasParent();
    std::string cursorText;
    for (int i = 0; i < kVisibleRows; ++i) {
        const int index = top_ + i;
        if (index >= count()) {
            break;
        }
        const int r = kFirstRow + i;
        std::string name;
        Colour colour = Colour::Value;
        char icon = glyph::Folder; // the glyph set's FOLDER and FILE (M5.1)
        if (parent && index == 0) {
            name = "../";
            colour = Colour::Name;
        } else {
            const FileEntry& e = entries_[static_cast<std::size_t>(index - (parent ? 1 : 0))];
            name = e.folder ? e.name + "/" : e.name;
            colour = e.folder ? Colour::Name : Colour::Value;
            icon = e.folder ? glyph::Folder : glyph::File;
            if (!e.folder) {
                const std::string size = sizeText(e.bytes);
                drawTextAt(fb, kCols - static_cast<int>(size.size()), r, size, Colour::Label);
            }
        }
        if (name.size() > kNameWidth) {
            name = name.substr(0, kNameWidth - 1) + "~";
        }
        drawTextAt(fb, 0, r, std::string_view(&icon, 1), icon == glyph::Folder ? Colour::Name : Colour::Label);
        drawTextAt(fb, kNameCol, r, name, colour);
        if (index == row_) {
            cursorText = name;
        }
    }
    if (count() > 0) {
        drawCursor(fb, kNameCol, kFirstRow + row_ - top_, cursorText);
    } else if (readable_ && ctx.store != nullptr) {
        drawTextAt(fb, kNameCol, kFirstRow, "NO FOLDERS OR WAV FILES", Colour::Empty);
    }

    // What an import does.
    const int slot = targetSlot(song);
    const int infoRow = kFirstRow + kVisibleRows + 1;
    const Instrument& inst = song.instruments[static_cast<std::size_t>(instrument_)];
    drawTextAt(fb, 0, infoRow, "IMPORT FOR INS", Colour::Label);
    drawTextAt(fb, 15, infoRow, hex2(static_cast<std::uint8_t>(instrument_)).view(), Colour::Value);
    drawTextAt(fb, 18, infoRow, "SLOT", Colour::Label);
    drawTextAt(fb, 23, infoRow, hex2(static_cast<std::uint8_t>(slot)).view(), Colour::Value);
    const std::string_view current = screen_util::fixedText(song.samples[static_cast<std::size_t>(slot)].file);
    drawTextAt(fb, 26, infoRow, current.empty() ? std::string_view("EMPTY") : current.substr(0, 13),
               current.empty() ? Colour::Empty : Colour::Name);
    if (inst.type != InstrumentType::Sample) {
        drawTextAt(fb, 0, infoRow + 1, "THE INSTRUMENT BECOMES A SAMPLE", Colour::Empty);
    }

    fb.hline(kCentre.x, cellY(kDecodeRow) - 2, kCentre.w, Colour::Grid);
    if (!message_.empty()) {
        drawTextAt(fb, 0, kDecodeRow, message_, messageOk_ ? Colour::Text : Colour::Warn);
    } else if (parent && row_ == 0) {
        drawTextAt(fb, 0, kDecodeRow, "A: THE FOLDER ABOVE", Colour::Text);
    } else if (count() > 0) {
        const FileEntry& e = entries_[static_cast<std::size_t>(row_ - (parent ? 1 : 0))];
        drawTextAt(fb, 0, kDecodeRow, e.folder ? "A: OPEN THIS FOLDER" : "A: IMPORT INTO THE SLOT", Colour::Text);
    }
}

} // namespace tracker::ui
