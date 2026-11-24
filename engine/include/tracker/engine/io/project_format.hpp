#pragma once

// The project file format, version 1 (DESIGN.md §5.6, decision 0017).
// Pure conversion between a Song and bytes: no file access (the engine makes
// no OS calls; the caller reads and writes files).
//
// Layout, all integers little-endian:
//
//   "TRKP"  u16 version (1)  u16 reserved (0)
//   chunk*  4-char id, u32 payload length, payload
//   "CRC "  u32 CRC-32 (IEEE) of every byte before this chunk   <- always last
//
// Chunks in version 1 (payload = the pool's bytes, in pool order):
//   PROJ  project settings (name, tempo, transpose, random seed)
//   ROWS  256 song rows x 8 tracks        CHNS  255 chains
//   PHRS  255 phrases                     INST  128 instruments
//   TABL  128 tables                      GROV  32 grooves
//   RACK  8 racks                         SMPL  128 sample slot names
//
// Reading is forgiving in the direction that keeps old files working:
//   - unknown chunks are skipped (newer files open in older builds);
//   - a missing chunk leaves that part of the song at its defaults;
//   - a chunk shorter than expected fills what it has, longer is truncated;
//   each of these is reported as a warning, never silently.
// It is strict where data would be wrong: bad magic, a newer major version,
// a truncated chunk, or a CRC mismatch is an error and loads nothing.

#include "tracker/engine/model/song.hpp"

#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace tracker::engine::io {

inline constexpr std::uint16_t kFormatVersion = 1;

std::vector<std::uint8_t> encodeProject(const model::Song& song);

struct DecodeResult {
    std::unique_ptr<model::Song> song; // null on error
    std::string error;
    std::vector<std::string> warnings;
};

// A sample slot's file name is joined to the project's samples/ folder, so it must
// be one plain name there: no separators, drive or stream colons, "." or "..",
// or control characters. Kit names ("KIT:...") are never paths and always pass.
bool isSafeSampleFileName(std::string_view name) noexcept;

// Sample slots whose names fail isSafeSampleFileName are emptied, with a warning.
DecodeResult decodeProject(std::span<const std::uint8_t> bytes);

// CRC-32 (IEEE 802.3, the one zip and PNG use). Exposed for tests.
std::uint32_t crc32(std::span<const std::uint8_t> bytes) noexcept;

} // namespace tracker::engine::io
