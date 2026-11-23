#pragma once

// Export to files (M4.1, decision 0033): the engine's exportSong() streamed into
// WAVs in one folder, so a long song never sits in memory. `bits` (M5.D5):
// 32 = float (the engine's samples exactly), 24 or 16 = PCM with TPDF dither.
//
//   mix.wav                 the song as it sounds (master included)
//   track-1.wav..track-8.wav   with stems: each track after its channel strip
//   send-a.wav, send-b.wav     with stems: the delay and reverb returns
//
// Stems are the master's input: summed they give the mix before the master EQ,
// limiter and volume. Stems that stayed silent are not kept. Each file is
// written as NAME.part and renamed when complete; files of an earlier export
// in the same folder are replaced. Not real-time code; any thread.

#include "tracker/engine/render/offline.hpp"

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace tracker::app {

struct ExportFilesResult {
    bool ok = false;
    std::string error;                       // when !ok (or cancelled)
    engine::ExportReport report;
    std::vector<std::filesystem::path> files; // written, mix first
};

// The file name of stream `stream` (0 = mix, 1 + i = stem i).
std::string exportFileName(int stream);

ExportFilesResult exportToFolder(const engine::model::Song& song, const engine::SampleBank& samples, int sampleRate,
                                 const std::filesystem::path& folder, const engine::ExportOptions& options,
                                 std::atomic<std::uint64_t>* framesDone = nullptr,
                                 const std::atomic<bool>* cancel = nullptr, int bits = 32);

} // namespace tracker::app
