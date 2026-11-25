#pragma once

// Physical input -> virtual pad bits (DESIGN.md §3.1). Reads every connected
// gamepad and the keyboard once per frame and ORs them together.
// Plain C++ types only: no SDL type may appear here.

#include "tracker/common/pad.hpp"

#include <atomic>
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
// Gamepads: D-pad (and left stick), A/B by label, Back = SELECT, Start = START,
// shoulders = L/R, and the face buttons labelled Y = START and X = SELECT.
InputConfig defaultInputConfig();

// True if the pad's east button should act as A. Pure, for testing.
bool eastIsA(FaceLayout layout, bool eastLabelledA) noexcept;

// True if the pad's north button is its Y (Xbox: Y on top, X on the left;
// Nintendo: X on top, Y on the left). Y doubles as START and X as SELECT,
// so either the face buttons or Start/Back reach those commands. Pure, for testing.
bool northIsY(FaceLayout layout, bool northLabelledY) noexcept;

// The key that completed a window shortcut (Return in Alt+Enter: fullscreen) is not
// a pad button until it is let go, or the same press would also act (Return is
// START). Scancodes as plain ints, 0 for none. Pure, for testing; thread-safe.
class ShortcutKey {
public:
    void pressed(int scancode) noexcept { key_.store(scancode, std::memory_order_relaxed); }
    // True if `scancode` is the shortcut's key and still held (`down`). Seeing it let
    // go ends the shortcut, so the key works again from its next press.
    bool swallows(int scancode, bool down) noexcept
    {
        if (scancode == 0 || key_.load(std::memory_order_relaxed) != scancode) {
            return false;
        }
        if (!down) {
            key_.store(0, std::memory_order_relaxed);
        }
        return down;
    }

private:
    std::atomic<int> key_{0};
};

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

    // The key pressed since the last call, by SDL scancode name ("Z", "Left Shift"), bound or
    // not; kGamepadPressName for a gamepad button; "" if none. For rebinding keys
    // on the Settings screen (M5.D3).
    std::string takeKeyPress();

    // True once after a gamepad's Share (or Capture) button was pressed (decision 0058).
    // Pads that present themselves as an Xbox 360 controller have none to send.
    bool takeSharePress();

    // Names of the connected gamepads (for status display / logs).
    std::vector<std::string> gamepadNames() const;

private:
    struct Impl;
    explicit Input(std::unique_ptr<Impl> impl);
    std::unique_ptr<Impl> impl_;
};

} // namespace tracker::platform
