#pragma once

// Physical input -> virtual pad bits (DESIGN.md §3.1). Reads every connected
// gamepad and the keyboard once per frame and ORs them together.
// Plain C++ types only: no SDL type may appear here.

#include "tracker/common/pad.hpp"

#include <memory>
#include <string>
#include <vector>

namespace tracker::platform {

// Which face button is the pad's A. Nintendo pads put A on the right (east),
// Xbox-style pads put A at the bottom (south).
enum class FaceLayout {
    ByLabel,  // follow what is printed on the pad, as reported by SDL (default)
    Xbox,     // south = A, east = B
    Nintendo, // east = A, south = B
};

// A keyboard key, by physical position (SDL scancode name, e.g. "Z", "Up",
// "Return", "Left Shift"). Positions, not letters, so AZERTY etc. match.
struct KeyBinding {
    std::string scancodeName;
    PadButton button;
};

struct InputConfig {
    std::vector<KeyBinding> keys;
    FaceLayout faceLayout = FaceLayout::ByLabel;
    bool leftStickAsDpad = true;
};

// Defaults: arrows = D-pad, X = A, Z = B, A = L, S = R,
// Left/Right Shift = SELECT, Return/Space = START.
InputConfig defaultInputConfig();

// True if the pad's east button should act as A. Pure, for testing.
bool eastIsA(FaceLayout layout, bool eastLabelledA) noexcept;

class Input {
public:
    // Returns nullptr and fills `error` on failure. Requires a live Runtime.
    // Key names that SDL does not recognise are reported in `warnings`.
    static std::unique_ptr<Input> create(const InputConfig& config, std::string& error,
                                         std::vector<std::string>& warnings);
    ~Input();
    Input(const Input&) = delete;
    Input& operator=(const Input&) = delete;

    // Call once per frame, after Window::pollEvents(). Opens newly connected
    // gamepads and closes removed ones.
    PadBits poll();

    // Names of the connected gamepads (for status display / logs).
    std::vector<std::string> gamepadNames() const;

private:
    struct Impl;
    explicit Input(std::unique_ptr<Impl> impl);
    std::unique_ptr<Impl> impl_;
};

} // namespace tracker::platform
