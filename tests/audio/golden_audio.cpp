// Golden audio (M1.8, PLAN.md §5.3).
//
//   tracker_golden_audio --write-demo OUT.trk     writes the fixture song
//   tracker_golden_audio --write-m2-demo OUT.trk  writes the M2 fixture (commands, table, swing)
//   tracker_golden_audio --write-chip-demo OUT.trk writes the M3.1 fixture (Pulse, Wave, Noise)
//   tracker_golden_audio --write-ceph-demo OUT.trk writes the CEPH fixture (decision 0052: every model)
//   tracker_golden_audio --write-rack-demo OUT.trk writes the M3.3 fixture (rack effects, FX sweep)
//   tracker_golden_audio --write-mix-demo OUT.trk  writes the M3 exit fixture (chip + samples, sends, master)
//   tracker_golden_audio --write-sweep-demo OUT.trk writes the M3 zipper listening test (FX-column filter sweep)
//   tracker_golden_audio --compare REF.wav ACTUAL.wav [TOLERANCE_LSB]
//   tracker_golden_audio --write-sample-project DIR   project.trk + samples/tone.wav
//   tracker_golden_audio --expect-sound FILE.wav      fails if FILE.wav is silent
//   tracker_golden_audio --compare-capture CAPTURE.wav EXPORT.wav
//       M4 exit criterion: a live capture (tracker --capture, 32-bit float) must
//       equal the start of the export of the same song (mix.wav), bit for bit
//
// --compare passes when both have the same format and length and no sample
// differs by more than kToleranceLsb (16-bit units). Renders on one platform
// are expected to be bit-exact; the tolerance absorbs cross-compiler float
// differences (std::sin in the starter kit, for one). With
// TRACKER_UPDATE_GOLDENS=1 it copies ACTUAL over REF instead: listen first.
#include "demo_song.hpp"

#include "tracker/engine/io/project_format.hpp"
#include "tracker/engine/io/wav_writer.hpp"
#include "tracker/engine/model/edit.hpp"
#include "tracker/engine/sample/sample_params.hpp"
#include "tracker/engine/sample/sample_data.hpp"
#include "tracker/platform/files.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace {

constexpr int kDefaultToleranceLsb = 2;
// Whatever the tolerance, the difference as a whole must stay tiny: an RMS
// difference above this (16-bit units) means the sound changed, not rounding.
constexpr double kMaxRmsDiffLsb = 4.0; // about -78 dB

bool updating()
{
#ifdef _MSC_VER
    char* v = nullptr;
    std::size_t n = 0;
    const bool on = _dupenv_s(&v, &n, "TRACKER_UPDATE_GOLDENS") == 0 && v != nullptr && v[0] == '1';
    std::free(v);
    return on;
#else
    const char* v = std::getenv("TRACKER_UPDATE_GOLDENS");
    return v != nullptr && v[0] == '1';
#endif
}

bool load(const char* path, std::vector<std::uint8_t>& bytes, std::shared_ptr<const tracker::engine::SampleData>& out)
{
    std::string error;
    if (!tracker::platform::readFile(path, bytes, error)) {
        std::fprintf(stderr, "%s\n", error.c_str());
        return false;
    }
    tracker::engine::DecodeResult r = tracker::engine::decodeWav(bytes, path);
    if (!r.sample) {
        std::fprintf(stderr, "%s: %s\n", path, r.error.c_str());
        return false;
    }
    out = r.sample;
    return true;
}

int writeDemo(const char* path, int which)
{
    const std::vector<std::uint8_t> file = tracker::engine::io::encodeProject(
        which == 6   ? *tracker::test::cephDemoSong()
        : which == 5 ? *tracker::test::filterSweepSong()
        : which == 4 ? *tracker::test::mixDemoSong()
        : which == 3 ? *tracker::test::rackDemoSong()
        : which == 2 ? *tracker::test::chipDemoSong()
        : which == 1 ? *tracker::test::m2DemoSong()
                     : *tracker::test::demoSong());
    std::string error;
    if (!tracker::platform::writeFileAtomic(path, file, error)) {
        std::fprintf(stderr, "%s\n", error.c_str());
        return 1;
    }
    std::printf("demo song written: %s (%zu bytes)\n", path, file.size());
    return 0;
}

// A project whose only sound is an imported sample (M2.7): instrument 00 plays
// samples/tone.wav, a 440 Hz sine, on track 1.
int writeSampleProject(const char* dir)
{
    using namespace tracker::engine::model;
    auto song = std::make_unique<Song>();
    for (const EditOp& op : setSampleFile(*song, 0x10, "tone.wav")) {
        apply(*song, op);
    }
    for (const EditOp& op : setInstrument(*song, 0, tracker::engine::makeSampleInstrument(0x10, "TONE"))) {
        apply(*song, op);
    }
    PhraseStep step;
    step.note = 48;
    step.instrument = 0;
    apply(*song, setPhraseStep(*song, 0, 0, step));
    apply(*song, setChainStep(*song, 0, 0, ChainStep{0, 0}));
    apply(*song, setSongCell(*song, 0, 0, 0));

    std::vector<float> tone(48000);
    for (std::size_t i = 0; i < tone.size(); ++i) {
        tone[i] = 0.5f * static_cast<float>(std::sin(6.283185307179586 * 440.0 * static_cast<double>(i) / 48000.0));
    }
    const std::filesystem::path root(dir);
    std::string error;
    if (!tracker::platform::writeFileAtomic(root / "project.trk", tracker::engine::io::encodeProject(*song), error) ||
        !tracker::platform::writeFileAtomic(root / "samples" / "tone.wav", tracker::engine::io::encodeWav16(tone, 1, 48000),
                                            error)) {
        std::fprintf(stderr, "%s\n", error.c_str());
        return 1;
    }
    std::printf("sample project written: %s\n", dir);
    return 0;
}

int compareCapture(const char* capturePath, const char* exportPath)
{
    std::vector<std::uint8_t> a;
    std::vector<std::uint8_t> b;
    std::shared_ptr<const tracker::engine::SampleData> capture;
    std::shared_ptr<const tracker::engine::SampleData> exported;
    if (!load(capturePath, a, capture) || !load(exportPath, b, exported)) {
        return 1;
    }
    if (capture->frames == 0 || capture->frames > exported->frames || capture->channels != exported->channels) {
        std::fprintf(stderr, "capture: %u frames x %d channels, export: %u x %d: cannot compare\n", capture->frames,
                     capture->channels, exported->frames, exported->channels);
        return 1;
    }
    std::size_t differing = 0;
    std::size_t first = 0;
    for (std::size_t i = 0; i < capture->pcm.size(); ++i) {
        if (capture->pcm[i] != exported->pcm[i]) {
            first = differing == 0 ? i : first;
            ++differing;
        }
    }
    std::printf("capture vs export: %u frames compared, %zu sample(s) differ%s\n", capture->frames, differing,
                differing == 0 ? ": bit-identical" : "");
    if (differing != 0) {
        std::printf("first difference at frame %zu: %.9g vs %.9g\n", first / 2, static_cast<double>(capture->pcm[first]),
                    static_cast<double>(exported->pcm[first]));
    }
    return differing == 0 ? 0 : 1;
}

int expectSound(const char* path)
{
    std::vector<std::uint8_t> bytes;
    std::shared_ptr<const tracker::engine::SampleData> wav;
    if (!load(path, bytes, wav)) {
        return 1;
    }
    float peak = 0.0f;
    for (float v : wav->pcm) {
        peak = std::max(peak, std::fabs(v));
    }
    std::printf("%s: peak %.3f\n", path, static_cast<double>(peak));
    return peak > 0.1f ? 0 : 1;
}

int compare(const char* refPath, const char* actualPath, int toleranceLsb)
{
    std::vector<std::uint8_t> actualBytes;
    std::shared_ptr<const tracker::engine::SampleData> actual;
    if (!load(actualPath, actualBytes, actual)) {
        return 1;
    }
    if (updating()) {
        std::string error;
        if (!tracker::platform::writeFileAtomic(refPath, actualBytes, error)) {
            std::fprintf(stderr, "%s\n", error.c_str());
            return 1;
        }
        std::printf("updated %s: listen to it before committing\n", refPath);
        return 0;
    }
    std::vector<std::uint8_t> refBytes;
    std::shared_ptr<const tracker::engine::SampleData> ref;
    if (!load(refPath, refBytes, ref)) {
        std::fprintf(stderr, "no usable reference; render, listen, then set TRACKER_UPDATE_GOLDENS=1 to accept\n");
        return 1;
    }
    if (ref->channels != actual->channels || ref->sampleRate != actual->sampleRate || ref->frames != actual->frames) {
        std::fprintf(stderr, "format differs: reference %d ch %d Hz %u frames, actual %d ch %d Hz %u frames\n",
                     ref->channels, ref->sampleRate, ref->frames, actual->channels, actual->sampleRate, actual->frames);
        return 1;
    }
    int maxDiff = 0;
    double sumSq = 0.0;
    std::size_t differing = 0;
    std::size_t first = 0;
    float peak = 0.0f;
    for (std::size_t i = 0; i < ref->pcm.size(); ++i) {
        const int a = static_cast<int>(std::lround(ref->pcm[i] * 32768.0f));
        const int b = static_cast<int>(std::lround(actual->pcm[i] * 32768.0f));
        const int d = std::abs(a - b);
        sumSq += static_cast<double>(d) * d;
        if (d != 0 && differing++ == 0) {
            first = i;
        }
        maxDiff = std::max(maxDiff, d);
        peak = std::max(peak, std::fabs(ref->pcm[i]));
    }
    const double rmsDiff = std::sqrt(sumSq / static_cast<double>(std::max<std::size_t>(1, ref->pcm.size())));
    std::printf("golden audio: %u frames, reference peak %.3f, %zu sample(s) differ, max %d LSB (tolerance %d), "
                "RMS difference %.3f LSB%s\n",
                ref->frames, static_cast<double>(peak), differing, maxDiff, toleranceLsb, rmsDiff,
                differing == 0 ? ", bit-exact" : "");
    if (differing != 0) {
        std::printf("  first difference at frame %zu\n", first / static_cast<std::size_t>(ref->channels));
    }
    if (peak < 0.05f) {
        std::fprintf(stderr, "the reference is (nearly) silent: the fixture is broken\n");
        return 1;
    }
    return maxDiff <= toleranceLsb && rmsDiff <= kMaxRmsDiffLsb ? 0 : 1;
}

} // namespace

int main(int argc, char** argv)
{
    if (argc == 3 && std::strcmp(argv[1], "--write-demo") == 0) {
        return writeDemo(argv[2], 0);
    }
    if (argc == 3 && std::strcmp(argv[1], "--write-m2-demo") == 0) {
        return writeDemo(argv[2], 1);
    }
    if (argc == 3 && std::strcmp(argv[1], "--write-chip-demo") == 0) {
        return writeDemo(argv[2], 2);
    }
    if (argc == 3 && std::strcmp(argv[1], "--write-rack-demo") == 0) {
        return writeDemo(argv[2], 3);
    }
    if (argc == 3 && std::strcmp(argv[1], "--write-mix-demo") == 0) {
        return writeDemo(argv[2], 4);
    }
    if (argc == 3 && std::strcmp(argv[1], "--write-sweep-demo") == 0) {
        return writeDemo(argv[2], 5);
    }
    if (argc == 3 && std::strcmp(argv[1], "--write-ceph-demo") == 0) {
        return writeDemo(argv[2], 6);
    }
    if ((argc == 4 || argc == 5) && std::strcmp(argv[1], "--compare") == 0) {
        return compare(argv[2], argv[3], argc == 5 ? std::atoi(argv[4]) : kDefaultToleranceLsb);
    }
    if (argc == 3 && std::strcmp(argv[1], "--write-sample-project") == 0) {
        return writeSampleProject(argv[2]);
    }
    if (argc == 4 && std::strcmp(argv[1], "--compare-capture") == 0) {
        return compareCapture(argv[2], argv[3]);
    }
    if (argc == 3 && std::strcmp(argv[1], "--expect-sound") == 0) {
        return expectSound(argv[2]);
    }
    std::fprintf(stderr, "usage: tracker_golden_audio --write-demo OUT.trk | --compare REF.wav ACTUAL.wav\n");
    return 2;
}
