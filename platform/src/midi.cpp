#include "tracker/platform/midi.hpp"

#include <RtMidi.h>

#include <algorithm>
#include <cctype>
#include <cstdlib>

namespace tracker::platform {

namespace {

std::string lower(std::string s)
{
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

template <typename Port>
std::vector<std::string> names()
{
    std::vector<std::string> out;
    try {
        Port port;
        const unsigned count = port.getPortCount();
        for (unsigned i = 0; i < count; ++i) {
            out.push_back(port.getPortName(i));
        }
    } catch (const RtMidiError&) {
        // No MIDI service: no ports.
    }
    return out;
}

} // namespace

std::vector<std::string> midiOutputNames() { return names<RtMidiOut>(); }
std::vector<std::string> midiInputNames() { return names<RtMidiIn>(); }

int findMidiPort(const std::vector<std::string>& names, const std::string& spec)
{
    if (spec.empty()) {
        return -1;
    }
    if (std::all_of(spec.begin(), spec.end(), [](unsigned char c) { return std::isdigit(c) != 0; })) {
        const int i = std::atoi(spec.c_str());
        return i >= 0 && i < static_cast<int>(names.size()) ? i : -1;
    }
    const std::string want = lower(spec);
    for (std::size_t i = 0; i < names.size(); ++i) {
        if (lower(names[i]).find(want) != std::string::npos) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

// --- Output ---------------------------------------------------------------------------

struct MidiOut::Impl {
    RtMidiOut port;
};

MidiOut::MidiOut(std::unique_ptr<Impl> impl, std::string name) : impl_(std::move(impl)), name_(std::move(name)) {}
MidiOut::~MidiOut() = default;

std::unique_ptr<MidiOut> MidiOut::open(int index, std::string& error)
{
    try {
        auto impl = std::make_unique<Impl>();
        if (index < 0 || index >= static_cast<int>(impl->port.getPortCount())) {
            error = "no MIDI output " + std::to_string(index);
            return nullptr;
        }
        const std::string name = impl->port.getPortName(static_cast<unsigned>(index));
        impl->port.openPort(static_cast<unsigned>(index), "GlyphBox");
        return std::unique_ptr<MidiOut>(new MidiOut(std::move(impl), name));
    } catch (const RtMidiError& e) {
        error = e.getMessage();
        return nullptr;
    }
}

void MidiOut::send(const std::uint8_t* bytes, std::size_t count) noexcept
{
    try {
        impl_->port.sendMessage(bytes, count);
    } catch (const RtMidiError&) {
        // A port that went away: nothing to do but drop the message.
    }
}

// --- Input ----------------------------------------------------------------------------

struct MidiIn::Impl {
    RtMidiIn port;
    Callback callback = nullptr;
    void* user = nullptr;
};

namespace {

void onMessage(double /*delta*/, std::vector<unsigned char>* message, void* data)
{
    auto* impl = static_cast<MidiIn::Impl*>(data);
    if (impl != nullptr && impl->callback != nullptr && message != nullptr && !message->empty()) {
        impl->callback(impl->user, message->data(), message->size());
    }
}

} // namespace

MidiIn::MidiIn(std::unique_ptr<Impl> impl, std::string name) : impl_(std::move(impl)), name_(std::move(name)) {}

MidiIn::~MidiIn()
{
    try {
        // Close first: that stops RtMidi's input thread (ALSA joins it; CoreMIDI and WinMM
        // stop calling back). Cancelling first only nulls the callback the running thread
        // may be about to call.
        impl_->port.closePort();
        impl_->port.cancelCallback();
    } catch (const RtMidiError&) {
    }
}

std::unique_ptr<MidiIn> MidiIn::open(int index, Callback callback, void* user, std::string& error)
{
    try {
        auto impl = std::make_unique<Impl>();
        if (index < 0 || index >= static_cast<int>(impl->port.getPortCount())) {
            error = "no MIDI input " + std::to_string(index);
            return nullptr;
        }
        impl->callback = callback;
        impl->user = user;
        const std::string name = impl->port.getPortName(static_cast<unsigned>(index));
        impl->port.ignoreTypes(true, false, true); // keep timing (clock, start, stop); drop SysEx and active sensing
        impl->port.setCallback(&onMessage, impl.get());
        impl->port.openPort(static_cast<unsigned>(index), "GlyphBox");
        return std::unique_ptr<MidiIn>(new MidiIn(std::move(impl), name));
    } catch (const RtMidiError& e) {
        error = e.getMessage();
        return nullptr;
    }
}

} // namespace tracker::platform
