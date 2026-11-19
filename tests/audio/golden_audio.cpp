// Golden audio (M1.8, PLAN.md §5.3).
//
//   tracker_golden_audio --write-demo OUT.trk     writes the fixture song
//   tracker_golden_audio --compare REF.wav ACTUAL.wav
//
// --compare passes when both have the same format and length and no sample
// differs by more than kToleranceLsb (16-bit units). Renders on one platform
// are expected to be bit-exact; the tolerance absorbs cross-compiler float
// differences (std::sin in the starter kit, for one). With
// TRACKER_UPDATE_GOLDENS=1 it copies ACTUAL over REF instead: listen first.
#include "demo_song.hpp"

#include "tracker/engine/io/project_format.hpp"
#include "tracker/engine/sample/sample_data.hpp"
#include "tracker/platform/files.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace {

constexpr int kToleranceLsb = 2;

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

int writeDemo(const char* path)
{
    const std::vector<std::uint8_t> file = tracker::engine::io::encodeProject(*tracker::test::demoSong());
    std::string error;
    if (!tracker::platform::writeFileAtomic(path, file, error)) {
        std::fprintf(stderr, "%s\n", error.c_str());
        return 1;
    }
    std::printf("demo song written: %s (%zu bytes)\n", path, file.size());
    return 0;
}

int compare(const char* refPath, const char* actualPath)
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
    std::size_t differing = 0;
    std::size_t first = 0;
    float peak = 0.0f;
    for (std::size_t i = 0; i < ref->pcm.size(); ++i) {
        const int a = static_cast<int>(std::lround(ref->pcm[i] * 32768.0f));
        const int b = static_cast<int>(std::lround(actual->pcm[i] * 32768.0f));
        const int d = std::abs(a - b);
        if (d != 0 && differing++ == 0) {
            first = i;
        }
        maxDiff = std::max(maxDiff, d);
        peak = std::max(peak, std::fabs(ref->pcm[i]));
    }
    std::printf("golden audio: %u frames, reference peak %.3f, %zu sample(s) differ, max %d LSB (tolerance %d)%s\n",
                ref->frames, static_cast<double>(peak), differing, maxDiff, kToleranceLsb,
                differing == 0 ? ", bit-exact" : "");
    if (differing != 0) {
        std::printf("  first difference at frame %zu\n", first / static_cast<std::size_t>(ref->channels));
    }
    if (peak < 0.05f) {
        std::fprintf(stderr, "the reference is (nearly) silent: the fixture is broken\n");
        return 1;
    }
    return maxDiff <= kToleranceLsb ? 0 : 1;
}

} // namespace

int main(int argc, char** argv)
{
    if (argc == 3 && std::strcmp(argv[1], "--write-demo") == 0) {
        return writeDemo(argv[2]);
    }
    if (argc == 4 && std::strcmp(argv[1], "--compare") == 0) {
        return compare(argv[2], argv[3]);
    }
    std::fprintf(stderr, "usage: tracker_golden_audio --write-demo OUT.trk | --compare REF.wav ACTUAL.wav\n");
    return 2;
}
