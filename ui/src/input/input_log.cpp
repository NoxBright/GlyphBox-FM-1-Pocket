#include "tracker/ui/input/input_log.hpp"

#include <algorithm>
#include <charconv>
#include <cstdio>
#include <iterator>
#include <string>
#include <utility>

namespace tracker::ui {

namespace {

constexpr std::string_view kHeader = "# tracker input log v1";

std::string_view trim(std::string_view s)
{
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t' || s.front() == '\r')) {
        s.remove_prefix(1);
    }
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r')) {
        s.remove_suffix(1);
    }
    return s;
}

template <typename T>
bool parseNumber(std::string_view s, T& out, int base)
{
    const auto* first = s.data();
    const auto* last = s.data() + s.size();
    auto [ptr, ec] = std::from_chars(first, last, out, base);
    return ec == std::errc() && ptr == last;
}

} // namespace

void InputLog::record(PadBits bits)
{
    bits &= kAllPadBits;
    if (changes_.empty() || changes_.back().bits != bits) {
        changes_.push_back({length_, bits});
    }
    ++length_;
}

PadBits InputLog::at(std::uint32_t frame) const noexcept
{
    if (frame >= length_ || changes_.empty()) {
        return 0;
    }
    // Last change at or before `frame`.
    auto it = std::upper_bound(changes_.begin(), changes_.end(), frame,
                               [](std::uint32_t f, const Change& c) { return f < c.frame; });
    return it == changes_.begin() ? 0 : std::prev(it)->bits;
}

std::string InputLog::serialize() const
{
    std::string out(kHeader);
    out += '\n';
    char line[32];
    for (const Change& c : changes_) {
        std::snprintf(line, sizeof(line), "%u %04X\n", static_cast<unsigned>(c.frame), static_cast<unsigned>(c.bits));
        out += line;
    }
    std::snprintf(line, sizeof(line), "end %u\n", static_cast<unsigned>(length_));
    out += line;
    return out;
}

bool InputLog::parse(std::string_view text, InputLog& out, std::string& error)
{
    InputLog log;
    bool sawHeader = false;
    bool sawEnd = false;
    int lineNo = 0;

    while (!text.empty()) {
        const std::size_t nl = text.find('\n');
        std::string_view line = trim(text.substr(0, nl));
        text = nl == std::string_view::npos ? std::string_view{} : text.substr(nl + 1);
        ++lineNo;

        auto fail = [&](const char* what) {
            error = "line " + std::to_string(lineNo) + ": " + what;
            return false;
        };

        if (line.empty()) {
            continue;
        }
        if (line[0] == '#') {
            if (!sawHeader && line == kHeader) {
                sawHeader = true;
            }
            continue;
        }
        if (!sawHeader) {
            return fail("missing '# tracker input log v1' header");
        }
        if (sawEnd) {
            return fail("data after 'end'");
        }

        const std::size_t sp = line.find(' ');
        if (sp == std::string_view::npos) {
            return fail("expected two fields");
        }
        const std::string_view first = line.substr(0, sp);
        const std::string_view second = trim(line.substr(sp + 1));

        if (first == "end") {
            std::uint32_t len = 0;
            if (!parseNumber(second, len, 10)) {
                return fail("bad length after 'end'");
            }
            if (!log.changes_.empty() && len <= log.changes_.back().frame) {
                return fail("length must be after the last change");
            }
            log.length_ = len;
            sawEnd = true;
            continue;
        }

        Change c{};
        unsigned bits = 0;
        if (!parseNumber(first, c.frame, 10) || !parseNumber(second, bits, 16) || bits > kAllPadBits) {
            return fail("expected '<frame> <hex bits>'");
        }
        if (!log.changes_.empty() && c.frame <= log.changes_.back().frame) {
            return fail("frames must increase");
        }
        c.bits = static_cast<PadBits>(bits);
        log.changes_.push_back(c);
    }

    if (!sawHeader) {
        error = "missing '# tracker input log v1' header";
        return false;
    }
    if (!sawEnd) {
        error = "missing 'end <length>' line";
        return false;
    }
    out = std::move(log);
    return true;
}

} // namespace tracker::ui
