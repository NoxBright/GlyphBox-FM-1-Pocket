// tracker-render: renders a project file to a WAV, headless (M1.8, DESIGN.md §5.5).
//
//   tracker-render PROJECT.trk OUT.wav [--seconds S] [--row R] [--rate HZ]
//
// Plays the song from row R (default 00) for S seconds (default 10) at HZ
// (default 48000) through the same engine as the app, as fast as possible,
// and writes 16-bit stereo PCM. Starter kit samples (KIT:<NAME>) are
// regenerated; other sample files arrive with sample import (M2.7).
// Exit code: 0 ok, 1 failure, 2 bad arguments.
#include "tracker/engine/io/project_format.hpp"
#include "tracker/engine/io/wav_writer.hpp"
#include "tracker/engine/render/offline.hpp"
#include "tracker/engine/version.hpp"
#include "tracker/platform/files.hpp"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace {

int usage()
{
    std::fprintf(stderr, "usage: tracker-render PROJECT.trk OUT.wav [--seconds S] [--row R] [--rate HZ]\n");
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
    for (int i = 1; i < argc; ++i) {
        const bool hasValue = i + 1 < argc;
        if (std::strcmp(argv[i], "--seconds") == 0 && hasValue) {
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
    if (paths.size() != 2 || seconds <= 0.0 || seconds > 3600.0 || row < 0 || row >= engine::model::kSongRows ||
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
    std::vector<std::string> missing;
    const engine::SampleBank bank = engine::kitSamplesFor(*project.song, rate, &missing);
    for (const std::string& m : missing) {
        std::fprintf(stderr, "warning: sample %s not loaded (sample import arrives in M2.7)\n", m.c_str());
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
    std::printf("tracker-render %s: %s -> %s, %.2f s at %d Hz, %llu events, peak %.3f, rendered in %.2f s\n",
                std::string(engine::versionString()).c_str(), paths[0].c_str(), paths[1].c_str(), seconds, rate,
                static_cast<unsigned long long>(r.events), static_cast<double>(r.peak), took);
    return 0;
}
