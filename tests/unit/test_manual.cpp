// M2.8: the command table in docs/MANUAL.md matches the code (M2 exit criterion).

#include "tracker/engine/model/commands.hpp"
#include "tracker/engine/rack/effect_info.hpp"

#include <doctest.h>

#include <fstream>
#include <sstream>
#include <string>
#include <vector>

using namespace tracker::engine::model;

namespace {

struct Row {
    std::string code;
    std::string name;
    std::string value;
};

std::string trim(const std::string& s)
{
    const auto a = s.find_first_not_of(' ');
    const auto b = s.find_last_not_of(' ');
    return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
}

// The rows between the commands:begin and commands:end markers, without the
// header and separator lines.
std::vector<Row> manualCommands(const std::string& text)
{
    std::vector<Row> rows;
    std::istringstream in(text);
    std::string line;
    bool inside = false;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line.find("<!-- commands:begin") != std::string::npos) {
            inside = true;
            continue;
        }
        if (line.find("<!-- commands:end") != std::string::npos) {
            break;
        }
        if (!inside || line.size() < 2 || line[0] != '|' || line.rfind("| Code", 0) == 0 || line.rfind("|---", 0) == 0) {
            continue;
        }
        std::vector<std::string> cells;
        std::size_t pos = 1;
        while (pos < line.size()) {
            const std::size_t bar = line.find('|', pos);
            if (bar == std::string::npos) {
                break;
            }
            cells.push_back(trim(line.substr(pos, bar - pos)));
            pos = bar + 1;
        }
        if (cells.size() >= 3) {
            rows.push_back({cells[0], cells[1], cells[2]});
        }
    }
    return rows;
}

} // namespace

TEST_CASE("the MANUAL's command table lists exactly the code's commands, in order")
{
    std::ifstream f(TRACKER_SOURCE_DIR "/docs/MANUAL.md", std::ios::binary);
    REQUIRE_MESSAGE(f.good(), "cannot read docs/MANUAL.md");
    std::ostringstream ss;
    ss << f.rdbuf();
    const std::vector<Row> rows = manualCommands(ss.str());

    REQUIRE(rows.size() == kCommands.size());
    for (std::size_t i = 0; i < kCommands.size(); ++i) {
        const CommandInfo& c = kCommands[i];
        CAPTURE(c.code);
        CHECK(rows[i].code == c.code);
        CHECK(rows[i].name == std::string(c.name));
        CHECK(rows[i].value == (c.value == CommandValue::TwoDigits ? "xy" : "xx"));
    }
}

TEST_CASE("the MANUAL's effects table lists every effect's parameters, in order")
{
    std::ifstream f(TRACKER_SOURCE_DIR "/docs/MANUAL.md", std::ios::binary);
    REQUIRE(f.good());
    std::ostringstream ss;
    ss << f.rdbuf();
    const std::string text = ss.str();
    const auto begin = text.find("<!-- effects:begin");
    const auto end = text.find("<!-- effects:end");
    REQUIRE(begin != std::string::npos);
    REQUIRE(end != std::string::npos);
    std::istringstream in(text.substr(begin, end - begin));
    std::vector<std::pair<std::string, std::string>> rows;
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line.rfind("| ", 0) != 0 || line.rfind("| Effect", 0) == 0) {
            continue;
        }
        const auto mid = line.find(" | ", 2);
        rows.emplace_back(trim(line.substr(2, mid - 2)), trim(line.substr(mid + 3, line.size() - mid - 5)));
    }
    using tracker::engine::EffectInfo;
    std::vector<std::pair<std::string, const EffectInfo*>> expected = {{"STRIP", &tracker::engine::stripInfo()}};
    for (auto t : tracker::engine::kEffectTypes) {
        if (t != EffectType::None) {
            expected.emplace_back(std::string(tracker::engine::effectInfo(t).name), &tracker::engine::effectInfo(t));
        }
    }
    expected.emplace_back("SEND A", &tracker::engine::mixerInfo(kBusA));
    expected.emplace_back("SEND B", &tracker::engine::mixerInfo(kBusB));
    expected.emplace_back("MASTER", &tracker::engine::mixerInfo(kMaster));
    REQUIRE(rows.size() == expected.size());
    for (std::size_t i = 0; i < expected.size(); ++i) {
        const EffectInfo& e = *expected[i].second;
        std::string params;
        for (int p = 0; p < e.paramCount; ++p) {
            // Separated by " · " (UTF-8 bytes C2 B7), as in the MANUAL.
            params += (p > 0 ? " \xC2\xB7 " : "") + std::to_string(p) + " " +
                      std::string(e.params[static_cast<std::size_t>(p)].name);
        }
        CAPTURE(expected[i].first);
        CHECK(rows[i].first == expected[i].first);
        CHECK(rows[i].second == params);
    }
}
