#include "tracker/platform/input.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <atomic>

namespace tracker::platform {

InputConfig defaultInputConfig()
{
    InputConfig c;
    c.keys = {
        {"Up", PadButton::Up},
        {"Down", PadButton::Down},
        {"Left", PadButton::Left},
        {"Right", PadButton::Right},
        {"X", PadButton::A},
        {"Z", PadButton::B},
        {"A", PadButton::L},
        {"S", PadButton::R},
        {"Left Shift", PadButton::Select},
        {"Right Shift", PadButton::Select},
        {"Return", PadButton::Start},
        {"Space", PadButton::Start},
    };
    return c;
}

bool northIsY(FaceLayout layout, bool northLabelledY) noexcept
{
    switch (layout) {
    case FaceLayout::Xbox: return true;
    case FaceLayout::Nintendo: return false;
    case FaceLayout::ByLabel: return northLabelledY;
    }
    return true;
}

bool eastIsA(FaceLayout layout, bool eastLabelledA) noexcept
{
    switch (layout) {
    case FaceLayout::Xbox: return false;
    case FaceLayout::Nintendo: return true;
    case FaceLayout::ByLabel: return eastLabelledA;
    }
    return false;
}

namespace {

struct ResolvedKey {
    SDL_Scancode scancode;
    PadBits bit;
};

struct OpenPad {
    SDL_Gamepad* pad = nullptr;
    SDL_JoystickID id = 0;
    bool stickUp = false, stickDown = false, stickLeft = false, stickRight = false;
};

// Stick-as-D-pad thresholds, with hysteresis so a stick resting near the edge
// does not flicker.
constexpr int kStickPress = 16000;
constexpr int kStickRelease = 12000;

bool stickDir(bool wasHeld, int value) noexcept { return wasHeld ? value > kStickRelease : value > kStickPress; }

// The virtual-pad bit for one physical gamepad button (0 if unused).
PadBits gamepadButtonBit(SDL_Gamepad* pad, SDL_GamepadButton b, FaceLayout layout) noexcept
{
    switch (b) {
    case SDL_GAMEPAD_BUTTON_DPAD_UP: return padBit(PadButton::Up);
    case SDL_GAMEPAD_BUTTON_DPAD_DOWN: return padBit(PadButton::Down);
    case SDL_GAMEPAD_BUTTON_DPAD_LEFT: return padBit(PadButton::Left);
    case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: return padBit(PadButton::Right);
    case SDL_GAMEPAD_BUTTON_BACK: return padBit(PadButton::Select);
    case SDL_GAMEPAD_BUTTON_START: return padBit(PadButton::Start);
    case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER: return padBit(PadButton::L);
    case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: return padBit(PadButton::R);
    case SDL_GAMEPAD_BUTTON_SOUTH:
    case SDL_GAMEPAD_BUTTON_EAST: {
        const bool eastLabelledA =
            SDL_GetGamepadButtonLabel(pad, SDL_GAMEPAD_BUTTON_EAST) == SDL_GAMEPAD_BUTTON_LABEL_A;
        const bool isEast = b == SDL_GAMEPAD_BUTTON_EAST;
        return padBit(isEast == eastIsA(layout, eastLabelledA) ? PadButton::A : PadButton::B);
    }
    case SDL_GAMEPAD_BUTTON_NORTH:
    case SDL_GAMEPAD_BUTTON_WEST: {
        // Y doubles as START, X as SELECT, by the label printed on the pad.
        const bool northLabelledY =
            SDL_GetGamepadButtonLabel(pad, SDL_GAMEPAD_BUTTON_NORTH) == SDL_GAMEPAD_BUTTON_LABEL_Y;
        const bool isNorth = b == SDL_GAMEPAD_BUTTON_NORTH;
        return padBit(isNorth == northIsY(layout, northLabelledY) ? PadButton::Start : PadButton::Select);
    }
    default: return 0;
    }
}

constexpr SDL_GamepadButton kMappedButtons[] = {
    SDL_GAMEPAD_BUTTON_DPAD_UP,       SDL_GAMEPAD_BUTTON_DPAD_DOWN,      SDL_GAMEPAD_BUTTON_DPAD_LEFT,
    SDL_GAMEPAD_BUTTON_DPAD_RIGHT,    SDL_GAMEPAD_BUTTON_BACK,           SDL_GAMEPAD_BUTTON_START,
    SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, SDL_GAMEPAD_BUTTON_SOUTH,
    SDL_GAMEPAD_BUTTON_EAST,          SDL_GAMEPAD_BUTTON_NORTH,          SDL_GAMEPAD_BUTTON_WEST,
};

} // namespace

struct Input::Impl {
    InputConfig config;
    std::vector<ResolvedKey> keys;
    std::vector<OpenPad> pads;
    bool subsystem = false;
    bool watching = false;

    // Presses seen between two polls. Polling alone samples the held state once
    // per frame, so a tap shorter than a frame could be missed; latching press
    // events guarantees every tap reaches the grammar. Event watches may run on
    // any thread that pushes events, hence atomic.
    std::atomic<PadBits> latched{0};
    // The last key pressed, bound or not (rebinding on the Settings screen, M5.D3),
    // or kPadPress for a gamepad button.
    static constexpr int kPadPress = -1;
    std::atomic<int> lastKey{SDL_SCANCODE_UNKNOWN};
    std::atomic<bool> share{false}; // the gamepad's Share / Capture button (SDL's MISC1)
    ShortcutKey shortcut; // Return after Alt+Enter, until let go

    static bool SDLCALL onEvent(void* userdata, SDL_Event* e)
    {
        auto* self = static_cast<Impl*>(userdata);
        PadBits bit = 0;
        if (e->type == SDL_EVENT_KEY_DOWN && !e->key.repeat && e->key.key == SDLK_RETURN && (e->key.mod & SDL_KMOD_ALT) != 0) {
            self->shortcut.pressed(static_cast<int>(e->key.scancode)); // Alt+Enter is the window's, not START
            return true;
        }
        if (e->type == SDL_EVENT_KEY_DOWN && !e->key.repeat) {
            self->lastKey.store(static_cast<int>(e->key.scancode), std::memory_order_relaxed);
            for (const ResolvedKey& k : self->keys) {
                if (k.scancode == e->key.scancode) {
                    bit |= k.bit;
                }
            }
        } else if (e->type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) {
            self->lastKey.store(kPadPress, std::memory_order_relaxed);
            if (e->gbutton.button == SDL_GAMEPAD_BUTTON_MISC1) {
                self->share.store(true, std::memory_order_relaxed);
            }
            if (SDL_Gamepad* g = SDL_GetGamepadFromID(e->gbutton.which)) {
                bit = gamepadButtonBit(g, static_cast<SDL_GamepadButton>(e->gbutton.button), self->config.faceLayout);
            }
        }
        if (bit) {
            self->latched.fetch_or(bit, std::memory_order_relaxed);
        }
        return true;
    }

    ~Impl()
    {
        if (watching) {
            SDL_RemoveEventWatch(&Impl::onEvent, this);
        }
        for (auto& p : pads) {
            SDL_CloseGamepad(p.pad);
        }
        if (subsystem) {
            SDL_QuitSubSystem(SDL_INIT_GAMEPAD);
        }
    }

    void syncGamepads()
    {
        int count = 0;
        SDL_JoystickID* ids = SDL_GetGamepads(&count);
        // Close pads that went away.
        pads.erase(std::remove_if(pads.begin(), pads.end(),
                                  [&](OpenPad& p) {
                                      const bool present = std::find(ids, ids + count, p.id) != ids + count;
                                      if (!present) {
                                          SDL_CloseGamepad(p.pad);
                                      }
                                      return !present;
                                  }),
                   pads.end());
        // Open new ones.
        for (int i = 0; i < count; ++i) {
            const bool known = std::any_of(pads.begin(), pads.end(), [&](const OpenPad& p) { return p.id == ids[i]; });
            if (!known) {
                if (SDL_Gamepad* g = SDL_OpenGamepad(ids[i])) {
                    pads.push_back(OpenPad{g, ids[i]});
                }
            }
        }
        SDL_free(ids);
    }

    PadBits readPad(OpenPad& p) const
    {
        PadBits bits = 0;
        for (SDL_GamepadButton b : kMappedButtons) {
            if (SDL_GetGamepadButton(p.pad, b)) {
                bits |= gamepadButtonBit(p.pad, b, config.faceLayout);
            }
        }

        if (config.leftStickAsDpad) {
            const int x = SDL_GetGamepadAxis(p.pad, SDL_GAMEPAD_AXIS_LEFTX);
            const int y = SDL_GetGamepadAxis(p.pad, SDL_GAMEPAD_AXIS_LEFTY);
            p.stickLeft = stickDir(p.stickLeft, -x);
            p.stickRight = stickDir(p.stickRight, x);
            p.stickUp = stickDir(p.stickUp, -y);
            p.stickDown = stickDir(p.stickDown, y);
            if (p.stickLeft) bits |= padBit(PadButton::Left);
            if (p.stickRight) bits |= padBit(PadButton::Right);
            if (p.stickUp) bits |= padBit(PadButton::Up);
            if (p.stickDown) bits |= padBit(PadButton::Down);
        }
        return bits;
    }
};

std::unique_ptr<Input> Input::create(const InputConfig& config, std::string& error, std::vector<std::string>& warnings)
{
    auto impl = std::make_unique<Impl>();
    impl->config = config;
    if (!SDL_InitSubSystem(SDL_INIT_GAMEPAD)) {
        error = std::string("gamepad init: ") + SDL_GetError();
        return nullptr;
    }
    impl->subsystem = true;

    for (const KeyBinding& k : config.keys) {
        const SDL_Scancode sc = SDL_GetScancodeFromName(k.scancodeName.c_str());
        if (sc == SDL_SCANCODE_UNKNOWN) {
            warnings.push_back("unknown key name: " + k.scancodeName);
            continue;
        }
        impl->keys.push_back(ResolvedKey{sc, padBit(k.button)});
    }
    impl->syncGamepads();
    impl->watching = SDL_AddEventWatch(&Impl::onEvent, impl.get());
    return std::unique_ptr<Input>(new Input(std::move(impl)));
}

Input::Input(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}

Input::~Input() = default;

PadBits Input::poll()
{
    impl_->syncGamepads();

    PadBits bits = 0;
    int numKeys = 0;
    const bool* keyboard = SDL_GetKeyboardState(&numKeys);
    for (const ResolvedKey& k : impl_->keys) {
        const bool down = static_cast<int>(k.scancode) < numKeys && keyboard[k.scancode];
        if (!impl_->shortcut.swallows(static_cast<int>(k.scancode), down) && down) {
            bits |= k.bit;
        }
    }
    for (OpenPad& p : impl_->pads) {
        bits |= impl_->readPad(p);
    }
    // Add presses that started and ended between two polls.
    bits |= impl_->latched.exchange(0, std::memory_order_relaxed);
    return bits;
}

std::string Input::takeKeyPress()
{
    const int key = impl_->lastKey.exchange(SDL_SCANCODE_UNKNOWN, std::memory_order_relaxed);
    if (key == SDL_SCANCODE_UNKNOWN) {
        return {};
    }
    if (key == Impl::kPadPress) {
        return std::string(kGamepadPressName);
    }
    const char* name = SDL_GetScancodeName(static_cast<SDL_Scancode>(key));
    return name != nullptr ? std::string(name) : std::string();
}

bool Input::takeSharePress()
{
    return impl_->share.exchange(false, std::memory_order_relaxed);
}

std::vector<std::string> Input::gamepadNames() const
{
    std::vector<std::string> names;
    for (const OpenPad& p : impl_->pads) {
        const char* n = SDL_GetGamepadName(p.pad);
        names.emplace_back(n ? n : "gamepad");
    }
    return names;
}

} // namespace tracker::platform
