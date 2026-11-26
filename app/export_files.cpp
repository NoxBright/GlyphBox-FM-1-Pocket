#include "export_files.hpp"

#include "tracker/engine/io/wav_writer.hpp"
#include "tracker/platform/files.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <fstream>
#include <memory>
#include <system_error>

namespace tracker::app {

namespace fs = std::filesystem;
using engine::StemTaps;

namespace {

constexpr int kStreams = 1 + StemTaps::kCount;

// One WAV being written: a placeholder header, the samples, then the real header.
struct WavStream {
    fs::path final;
    fs::path part;
    std::ofstream out;
    std::uint64_t frames = 0;
    std::uint32_t dither = 0;          // PCM: the dither's state (M5.D5)
    std::vector<std::uint8_t> pcm;     // PCM: the block being converted
};

class FileSink : public engine::ExportSink {
public:
    FileSink(const fs::path& folder, bool stems, int rate, int bits)
        : rate_(rate), bits_(bits == 16 || bits == 24 ? bits : 32),
          maxFrames_(engine::io::wavMaxFrames(bits_ == 32 ? engine::io::kFloatHeaderBytes : engine::io::kPcmHeaderBytes, 2, bits_ / 8))
    {
        for (int s = 0; s < (stems ? kStreams : 1); ++s) {
            auto w = std::make_unique<WavStream>();
            w->final = folder / exportFileName(s);
            w->part = folder / (exportFileName(s) + ".part");
            w->dither = 0x9E3779B9u + static_cast<std::uint32_t>(s) * 0x85EBCA6Bu; // fixed: the same export, the same bytes
            w->out.open(w->part, std::ios::binary | std::ios::trunc);
            if (!w->out) {
                error_ = "cannot write " + platform::pathText(w->part);
                return;
            }
            const auto head = header(0);
            w->out.write(reinterpret_cast<const char*>(head.data()), static_cast<std::streamsize>(head.size()));
            streams_[static_cast<std::size_t>(s)] = std::move(w);
        }
    }

    std::vector<std::uint8_t> header(std::uint64_t frames) const
    {
        return bits_ == 32 ? engine::io::wavFloatHeader(frames, 2, rate_) : engine::io::wavPcmHeader(frames, 2, rate_, bits_);
    }

    bool ok() const noexcept { return error_.empty(); }
    const std::string& error() const noexcept { return error_; }

    bool write(int stream, std::span<const float> stereo) override
    {
        WavStream* w = stream >= 0 && stream < kStreams ? streams_[static_cast<std::size_t>(stream)].get() : nullptr;
        if (w == nullptr) {
            return true; // not wanted
        }
        // A WAV holds at most ~4 GB (over an hour of 192 kHz float): the rest is left out,
        // so the header always tells the truth.
        const std::uint64_t room = maxFrames_ - std::min(maxFrames_, w->frames);
        if (room < stereo.size() / 2) {
            stereo = stereo.first(static_cast<std::size_t>(room) * 2);
        }
        if (stereo.empty()) {
            return true;
        }
        if (bits_ == 32) {
            w->out.write(reinterpret_cast<const char*>(stereo.data()), static_cast<std::streamsize>(stereo.size_bytes()));
        } else {
            w->pcm.clear();
            engine::io::appendPcm(stereo, bits_, w->dither, w->pcm);
            w->out.write(reinterpret_cast<const char*>(w->pcm.data()), static_cast<std::streamsize>(w->pcm.size()));
        }
        w->frames += stereo.size() / 2;
        if (!w->out) {
            error_ = "write failed: " + platform::pathText(w->part);
            return false;
        }
        return true;
    }

    // Finishes every file; keeps stream s only if keep[s]. Returns the kept files.
    std::vector<fs::path> finish(const std::array<bool, kStreams>& keep)
    {
        // First every file's header, closed and checked; only when all of them are whole does
        // any take the place of the last export's file. A failure partway never leaves a new
        // mix beside old stems.
        for (const auto& stream : streams_) {
            WavStream* w = stream.get();
            if (w == nullptr) {
                continue;
            }
            const auto head = header(w->frames);
            w->out.seekp(0);
            w->out.write(reinterpret_cast<const char*>(head.data()), static_cast<std::streamsize>(head.size()));
            w->out.close();
            if (!w->out.good() && error_.empty()) {
                error_ = "write failed: " + platform::pathText(w->part);
            }
        }
        std::vector<fs::path> kept;
        for (int s = 0; s < kStreams; ++s) {
            WavStream* w = streams_[static_cast<std::size_t>(s)].get();
            if (w == nullptr) {
                continue;
            }
            std::error_code ec;
            if (!error_.empty() || !keep[static_cast<std::size_t>(s)]) {
                fs::remove(w->part, ec);
                continue;
            }
            fs::rename(w->part, w->final, ec);
            if (ec) {
                error_ = "cannot rename " + platform::pathText(w->part) + ": " + ec.message();
                fs::remove(w->part, ec);
                continue;
            }
            kept.push_back(w->final);
        }
        return kept;
    }

private:
    int rate_;
    int bits_;
    std::uint64_t maxFrames_;
    std::array<std::unique_ptr<WavStream>, kStreams> streams_{};
    std::string error_;
};

} // namespace

std::string exportFileName(int stream)
{
    if (stream == 0) {
        return "mix.wav";
    }
    const int stem = stream - 1;
    if (stem == StemTaps::kSendA) {
        return "send-a.wav";
    }
    if (stem == StemTaps::kSendB) {
        return "send-b.wav";
    }
    return "track-" + std::to_string(stem + 1) + ".wav";
}

ExportFilesResult exportToFolder(const engine::model::Song& song, const engine::SampleBank& samples, int sampleRate,
                                 const fs::path& folder, const engine::ExportOptions& options,
                                 std::atomic<std::uint64_t>* framesDone, const std::atomic<bool>* cancel, int bits)
{
    ExportFilesResult result;
    std::error_code ec;
    fs::create_directories(folder, ec);
    if (ec) {
        result.error = "cannot create " + platform::pathText(folder) + ": " + ec.message();
        return result;
    }
    // An earlier export's files stay until this one has succeeded (see below), so a cancelled
    // or failed export never costs the last good one.
    FileSink sink(folder, options.stems, sampleRate, bits);
    if (!sink.ok()) {
        result.error = sink.error();
        sink.finish({});
        return result;
    }
    result.report = engine::exportSong(song, samples, sampleRate, options, sink, framesDone, cancel);
    std::array<bool, kStreams> keep{};
    keep[0] = !result.report.cancelled && !result.report.failed;
    for (int i = 0; i < StemTaps::kCount; ++i) {
        keep[static_cast<std::size_t>(i) + 1] = keep[0] && result.report.stemPeaks[static_cast<std::size_t>(i)] > 0.0f;
    }
    result.files = sink.finish(keep);
    if (result.report.cancelled) {
        result.error = "cancelled";
    } else if (result.report.failed || !sink.ok()) {
        // Not done: the files of the last good export stay where they are.
        result.error = sink.error().empty() ? std::string("a write failed") : sink.error();
    } else {
        result.ok = true;
        // Done: the new files replaced the old ones; an old stem this export did not write (silent
        // this time, or stems off) must not linger beside them.
        for (int s = 0; s < kStreams; ++s) {
            if (!keep[static_cast<std::size_t>(s)]) {
                fs::remove(folder / exportFileName(s), ec);
            }
        }
    }
    return result;
}

} // namespace tracker::app
