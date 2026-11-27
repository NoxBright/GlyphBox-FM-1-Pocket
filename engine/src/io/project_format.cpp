#include "tracker/engine/io/project_format.hpp"
#include "tracker/engine/synth/shark_params.hpp"

#include "tracker/engine/sample/starter_kit.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <string_view>

namespace tracker::engine::io {

namespace {

using namespace model;

constexpr std::array<char, 4> kMagic = {'T', 'R', 'K', 'P'};
constexpr std::size_t kHeaderSize = 8;
constexpr std::size_t kChunkHeaderSize = 8;
constexpr std::size_t kProjectPayloadSize = 24;

using ChunkId = std::array<char, 4>;

constexpr ChunkId id(const char (&s)[5]) noexcept { return {s[0], s[1], s[2], s[3]}; }

constexpr ChunkId kProj = id("PROJ");
constexpr ChunkId kRows = id("ROWS");
constexpr ChunkId kChns = id("CHNS");
constexpr ChunkId kPhrs = id("PHRS");
constexpr ChunkId kInst = id("INST");
constexpr ChunkId kTabl = id("TABL");
constexpr ChunkId kGrov = id("GROV");
constexpr ChunkId kRack = id("RACK");
constexpr ChunkId kSmpl = id("SMPL");
constexpr ChunkId kMixr = id("MIXR"); // M3.5: optional, older files simply lack it
constexpr ChunkId kWave = id("WAVE"); // M3.7: optional, drawn waves
constexpr ChunkId kSlce = id("SLCE"); // decision 0056: optional, slice starts
constexpr ChunkId kPset = id("PSET"); // decision 0060: optional, phrase settings
constexpr ChunkId kVoic = id("VOIC"); // decision 0072: optional, instruments' voice settings
constexpr ChunkId kShrk = id("SHRK"); // decision 0073: optional, SHARK settings
constexpr ChunkId kCrc = id("CRC ");

void put16(std::vector<std::uint8_t>& b, std::uint16_t v)
{
    b.push_back(static_cast<std::uint8_t>(v));
    b.push_back(static_cast<std::uint8_t>(v >> 8));
}

void put32(std::vector<std::uint8_t>& b, std::uint32_t v)
{
    for (int i = 0; i < 4; ++i) {
        b.push_back(static_cast<std::uint8_t>(v >> (8 * i)));
    }
}

std::uint16_t get16(const std::uint8_t* p) noexcept { return static_cast<std::uint16_t>(p[0] | (p[1] << 8)); }

std::uint32_t get32(const std::uint8_t* p) noexcept
{
    return std::uint32_t{p[0]} | (std::uint32_t{p[1]} << 8) | (std::uint32_t{p[2]} << 16) | (std::uint32_t{p[3]} << 24);
}

void putChunk(std::vector<std::uint8_t>& out, ChunkId cid, std::span<const std::uint8_t> payload)
{
    out.insert(out.end(), cid.begin(), cid.end());
    put32(out, static_cast<std::uint32_t>(payload.size()));
    out.insert(out.end(), payload.begin(), payload.end());
}

// The byte pools are plain byte arrays (static_asserts in song.hpp guarantee no
// padding and byte alignment), so their memory is their file representation.
template <typename Pool>
std::span<const std::uint8_t> bytesOf(const Pool& pool) noexcept
{
    static_assert(std::is_trivially_copyable_v<Pool>);
    return {reinterpret_cast<const std::uint8_t*>(&pool), sizeof(Pool)};
}

template <typename Pool>
std::span<std::uint8_t> bytesOf(Pool& pool) noexcept
{
    return {reinterpret_cast<std::uint8_t*>(&pool), sizeof(Pool)};
}

// ProjectSettings holds 16- and 32-bit fields: written field by field, so the
// file does not depend on the machine's byte order or struct padding.
std::vector<std::uint8_t> encodeSettings(const ProjectSettings& p)
{
    std::vector<std::uint8_t> b(p.name.begin(), p.name.end());
    put16(b, p.tempo);
    b.push_back(static_cast<std::uint8_t>(p.transpose));
    b.push_back(0);
    put32(b, p.randomSeed);
    return b;
}

void decodeSettings(std::span<const std::uint8_t> b, ProjectSettings& p)
{
    // Start from the defaults' bytes, so whatever a short chunk lacks keeps its default
    // (zeros would mean tempo 20 after the clamp, and random seed 0).
    const std::vector<std::uint8_t> defaults = encodeSettings(ProjectSettings{});
    std::array<std::uint8_t, kProjectPayloadSize> full{};
    std::copy_n(defaults.begin(), std::min(defaults.size(), full.size()), full.begin());
    std::copy_n(b.begin(), std::min(b.size(), full.size()), full.begin());
    std::memcpy(p.name.data(), full.data(), p.name.size());
    p.tempo = std::clamp(get16(full.data() + 16), kMinTempo, kMaxTempo);
    p.transpose = static_cast<std::int8_t>(full[18]);
    p.randomSeed = get32(full.data() + 20);
}

std::string chunkName(ChunkId c) { return std::string(c.begin(), c.end()); }

} // namespace

std::uint32_t crc32(std::span<const std::uint8_t> bytes) noexcept
{
    static const auto table = [] {
        std::array<std::uint32_t, 256> t{};
        for (std::uint32_t i = 0; i < 256; ++i) {
            std::uint32_t c = i;
            for (int k = 0; k < 8; ++k) {
                c = (c & 1u) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            }
            t[i] = c;
        }
        return t;
    }();
    std::uint32_t c = 0xFFFFFFFFu;
    for (std::uint8_t b : bytes) {
        c = table[(c ^ b) & 0xFFu] ^ (c >> 8);
    }
    return c ^ 0xFFFFFFFFu;
}

std::vector<std::uint8_t> encodeProject(const Song& song)
{
    std::vector<std::uint8_t> out(kMagic.begin(), kMagic.end());
    put16(out, kFormatVersion);
    put16(out, 0);
    putChunk(out, kProj, encodeSettings(song.project));
    putChunk(out, kRows, bytesOf(song.rows));
    putChunk(out, kChns, bytesOf(song.chains));
    putChunk(out, kPhrs, bytesOf(song.phrases));
    putChunk(out, kInst, bytesOf(song.instruments));
    putChunk(out, kTabl, bytesOf(song.tables));
    putChunk(out, kGrov, bytesOf(song.grooves));
    putChunk(out, kRack, bytesOf(song.racks));
    putChunk(out, kSmpl, bytesOf(song.samples));
    putChunk(out, kMixr, bytesOf(song.mixer));
    putChunk(out, kWave, bytesOf(song.waves));
    putChunk(out, kSlce, bytesOf(song.slices));
    putChunk(out, kPset, bytesOf(song.phraseSettings));
    putChunk(out, kVoic, bytesOf(song.voices));
    putChunk(out, kShrk, bytesOf(song.sharks));
    std::vector<std::uint8_t> crc;
    put32(crc, crc32(out));
    putChunk(out, kCrc, crc);
    return out;
}

DecodeResult decodeProject(std::span<const std::uint8_t> bytes)
{
    DecodeResult r;
    if (bytes.size() < kHeaderSize || !std::equal(kMagic.begin(), kMagic.end(), bytes.begin())) {
        r.error = "not a GlyphBox project file";
        return r;
    }
    const std::uint16_t version = get16(bytes.data() + 4);
    if (version == 0 || version > kFormatVersion) {
        r.error = "made by a newer version of GlyphBox (format " + std::to_string(version) + ")";
        return r;
    }

    auto song = std::make_unique<Song>();
    bool seen[15] = {};
    bool sawCrc = false;
    std::size_t pos = kHeaderSize;

    while (pos < bytes.size()) {
        if (bytes.size() - pos < kChunkHeaderSize) {
            r.error = "file ends in the middle of a chunk header";
            return r;
        }
        ChunkId cid;
        std::memcpy(cid.data(), bytes.data() + pos, 4);
        const std::uint32_t len = get32(bytes.data() + pos + 4);
        const std::size_t payloadAt = pos + kChunkHeaderSize;
        if (len > bytes.size() - payloadAt) {
            r.error = "chunk " + chunkName(cid) + " is cut short";
            return r;
        }
        const std::span<const std::uint8_t> payload = bytes.subspan(payloadAt, len);

        if (cid == kCrc) {
            if (len != 4 || get32(payload.data()) != crc32(bytes.first(pos))) {
                r.error = "the file is damaged (checksum mismatch)";
                return r;
            }
            sawCrc = true;
            pos = payloadAt + len;
            if (pos != bytes.size()) {
                r.warnings.push_back("data after the checksum was ignored");
            }
            break;
        }

        auto fill = [&](int index, std::span<std::uint8_t> target) {
            seen[index] = true;
            const std::size_t n = std::min(target.size(), payload.size());
            std::copy_n(payload.begin(), n, target.begin());
            if (payload.size() < target.size()) {
                r.warnings.push_back("chunk " + chunkName(cid) + " is shorter than expected; the rest keeps defaults");
            } else if (payload.size() > target.size()) {
                r.warnings.push_back("chunk " + chunkName(cid) + " is longer than expected; extra data ignored");
            }
        };

        if (cid == kProj) {
            seen[0] = true;
            decodeSettings(payload, song->project);
            if (payload.size() < kProjectPayloadSize) {
                r.warnings.push_back("chunk PROJ is shorter than expected; the rest keeps defaults");
            } else if (payload.size() > kProjectPayloadSize) {
                r.warnings.push_back("chunk PROJ is longer than expected; extra data ignored");
            }
        } else if (cid == kRows) {
            fill(1, bytesOf(song->rows));
        } else if (cid == kChns) {
            fill(2, bytesOf(song->chains));
        } else if (cid == kPhrs) {
            fill(3, bytesOf(song->phrases));
        } else if (cid == kInst) {
            fill(4, bytesOf(song->instruments));
        } else if (cid == kTabl) {
            fill(5, bytesOf(song->tables));
        } else if (cid == kGrov) {
            fill(6, bytesOf(song->grooves));
        } else if (cid == kRack) {
            fill(7, bytesOf(song->racks));
        } else if (cid == kSmpl) {
            fill(8, bytesOf(song->samples));
        } else if (cid == kMixr) {
            fill(9, bytesOf(song->mixer));
        } else if (cid == kWave) {
            fill(10, bytesOf(song->waves));
        } else if (cid == kSlce) {
            fill(11, bytesOf(song->slices));
        } else if (cid == kPset) {
            fill(12, bytesOf(song->phraseSettings));
        } else if (cid == kVoic) {
            fill(13, bytesOf(song->voices));
        } else if (cid == kShrk) {
            fill(14, bytesOf(song->sharks));
        } else {
            r.warnings.push_back("unknown chunk " + chunkName(cid) + " skipped (made by a newer version?)");
        }
        pos = payloadAt + len;
    }

    if (!sawCrc) {
        r.warnings.push_back("no checksum: the file could not be verified");
    }
    constexpr std::string_view names[9] = {"PROJ", "ROWS", "CHNS", "PHRS", "INST", "TABL", "GROV", "RACK", "SMPL"};
    for (int i = 0; i < 9; ++i) {
        if (!seen[i]) {
            r.warnings.push_back("chunk " + std::string(names[i]) + " missing; defaults used");
        }
    }
    // A name from the file is joined to samples/ when loading and saving: keep only plain names.
    for (std::size_t i = 0; i < song->samples.size(); ++i) {
        auto& file = song->samples[i].file;
        const std::string_view name(file.data(), static_cast<std::size_t>(std::find(file.begin(), file.end(), '\0') - file.begin()));
        if (!isSafeSampleFileName(name)) {
            r.warnings.push_back("sample slot " + std::to_string(i) + ": the name is not a plain file name; slot emptied");
            file.fill('\0');
        }
    }
    // Decision 0073: CEPH's SUPER model became the SHARK instrument. A CEPH instrument still set
    // to it is made a SHARK with the nearest settings, so the song sounds as it did.
    for (int i = 0; i < kInstrumentCount; ++i) {
        convertCephSuper(*song, i);
    }
    r.song = std::move(song);
    return r;
}

bool isSafeSampleFileName(std::string_view name) noexcept
{
    if (name.starts_with(kKitPrefix)) {
        return true;
    }
    if (name == "." || name == "..") {
        return false;
    }
    for (const char ch : name) {
        const auto c = static_cast<unsigned char>(ch);
        if (c < 0x20 || c == 0x7F || ch == '/' || ch == '\\' || ch == ':') {
            return false;
        }
    }
    return true;
}

} // namespace tracker::engine::io
