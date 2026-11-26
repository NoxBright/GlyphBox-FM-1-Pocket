// glyphbox-render: renders a project file to a WAV, headless (M1.8, DESIGN.md §5.5).
//
//   glyphbox-render PROJECT.trk OUT.wav [--seconds S] [--row R] [--rate HZ]
//   glyphbox-render PROJECT.trk --export DIR [--mix-only] [--bits 32|24|16] [--row R] [--rate HZ]
//
// The first form plays the song from row R (default 00) for S seconds
// (default 10) at HZ (default 48000) through the same engine as the app, as
// fast as possible, and writes 16-bit stereo PCM. The second exports like the
// Project screen (M4.1): the song once plus its tail, as 32-bit float WAVs in
// DIR: mix.wav and the stems (track-N.wav, send-a.wav, send-b.wav). Starter kit samples (KIT:<NAME>) are
// regenerated; other samples are read from the samples/ folder next to the
// project file.
// Exit code: 0 ok, 1 failure, 2 bad arguments.
#include "tracker/engine/io/project_format.hpp"
#include "tracker/engine/io/wav_writer.hpp"
#include "tracker/engine/render/offline.hpp"
#include "tracker/engine/sample/sample_data.hpp"
#include "tracker/engine/version.hpp"
#include "tracker/platform/files.hpp"

#include "export_files.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

namespace {

int usage()
{
    std::fprintf(stderr, "usage: glyphbox-render PROJECT.trk OUT.wav [--seconds S] [--row R] [--rate HZ]\n"
                         "       glyphbox-render PROJECT.trk --export DIR [--mix-only] [--bits 32|24|16] [--row R] [--rate HZ]\n");
    return 2;
}

} // namespace

int main(int argc, char** argv)
{
    using namespace tracker;
    std::vector<std::string> paths;
    double seconds = 10.0;
    int row = 0;
    int rate = 48000;
    std::string exportDir;
    bool mixOnly = false;
    int bits = 32; // export WAV format (M5.D5)
    for (int i = 1; i < argc; ++i) {
        const bool hasValue = i + 1 < argc;
        if (std::strcmp(argv[i], "--export") == 0 && hasValue) {
            exportDir = argv[++i];
        } else if (std::strcmp(argv[i], "--mix-only") == 0) {
            mixOnly = true;
        } else if (std::strcmp(argv[i], "--bits") == 0 && hasValue) {
            bits = std::atoi(argv[++i]);
            if (bits != 16 && bits != 24 && bits != 32) {
                std::fprintf(stderr, "--bits takes 32, 24 or 16\n");
                return usage();
            }
        } else if (std::strcmp(argv[i], "--seconds") == 0 && hasValue) {
            seconds = std::atof(argv[++i]);
        } else if (std::strcmp(argv[i], "--row") == 0 && hasValue) {
            row = std::atoi(argv[++i]);
        } else if (std::strcmp(argv[i], "--rate") == 0 && hasValue) {
            rate = std::atoi(argv[++i]);
        } else if (argv[i][0] == '-' && argv[i][1] == '-') {
            std::fprintf(stderr, "unknown option: %s\n", argv[i]);
            return usage();
        } else {
            paths.emplace_back(argv[i]);
        }
    }
    if (paths.size() != (exportDir.empty() ? 2u : 1u) || seconds <= 0.0 || seconds > 3600.0 || row < 0 || row >= engine::model::kSongRows ||
        rate < 8000 || rate > 192000) {
        return usage();
    }

    std::vector<std::uint8_t> bytes;
    std::string error;
    if (!platform::readFile(paths[0], bytes, error)) {
        std::fprintf(stderr, "%s\n", error.c_str());
        return 1;
    }
    const engine::io::DecodeResult project = engine::io::decodeProject(bytes);
    if (!project.song) {
        std::fprintf(stderr, "%s: %s\n", paths[0].c_str(), project.error.c_str());
        return 1;
    }
    for (const std::string& w : project.warnings) {
        std::fprintf(stderr, "warning: %s\n", w.c_str());
    }
    engine::SampleBank bank = engine::kitSamplesFor(*project.song, rate);
    const std::filesystem::path samples = std::filesystem::path(paths[0]).parent_path() / "samples";
    for (std::size_t i = 0; i < bank.size(); ++i) {
        const auto& file = project.song->samples[i].file;
        const std::string name(file.data(),
                               static_cast<std::size_t>(std::find(file.begin(), file.end(), '\0') - file.begin()));
        if (bank[i] || name.empty()) {
            continue;
        }
        std::vector<std::uint8_t> wav;
        std::string why;
        if (!engine::io::isSafeSampleFileName(name)) {
            why = "not a plain file name";
        } else if (platform::readFile(samples / std::filesystem::path(std::u8string(name.begin(), name.end())), wav, why, engine::kMaxWavFileBytes)) {
            engine::DecodeResult d = engine::decodeWav(wav, name);
            bank[i] = d.sample;
            why = d.error;
        }
        if (!bank[i]) {
            std::fprintf(stderr, "warning: sample %s not loaded: %s\n", name.c_str(), why.c_str());
        }
    }

    if (!exportDir.empty()) {
        engine::ExportOptions options;
        options.startRow = row;
        options.stems = !mixOnly;
        const auto start = std::chrono::steady_clock::now();
        const app::ExportFilesResult r = app::exportToFolder(*project.song, bank, rate, exportDir, options, nullptr, nullptr, bits);
        const double took = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        if (!r.ok) {
            std::fprintf(stderr, "export failed: %s\n", r.error.c_str());
            return 1;
        }
        const double length = static_cast<double>(r.report.frames) / rate;
        std::printf("glyphbox-render %s: %s -> %s: %zu file(s), song %.2f s%s, with tail %.2f s, %llu events, peak %.3f, "
                    "rendered in %.2f s (%.0fx real time)\n",
                    std::string(engine::versionString()).c_str(), paths[0].c_str(), exportDir.c_str(), r.files.size(),
                    static_cast<double>(r.report.songFrames) / rate, r.report.ended ? "" : " (cut)", length,
                    static_cast<unsigned long long>(r.report.events), static_cast<double>(r.report.peak), took,
                    took > 0.0 ? length / took : 0.0);
        return 0;
    }

    const auto frames = static_cast<std::uint64_t>(seconds * rate + 0.5);
    const auto start = std::chrono::steady_clock::now();
    const engine::RenderResult r = engine::renderSong(*project.song, bank, rate, frames, row);
    const double took = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();

    const std::vector<std::uint8_t> wav = engine::io::encodeWav16(r.stereo, 2, rate);
    if (!platform::writeFileAtomic(paths[1], wav, error)) {
        std::fprintf(stderr, "%s\n", error.c_str());
        return 1;
    }
    std::printf("glyphbox-render %s: %s -> %s, %.2f s at %d Hz, %llu events, peak %.3f, rendered in %.2f s\n",
                std::string(engine::versionString()).c_str(), paths[0].c_str(), paths[1].c_str(), seconds, rate,
                static_cast<unsigned long long>(r.events), static_cast<double>(r.peak), took);
    return 0;
}
