#pragma once

// MIDI ports (M4.2, decision 0034), through RtMidi: WinMM on Windows, CoreMIDI
// on macOS. Plain C++ types only: no RtMidi type appears here.
//
// Ports are chosen by index into the current name list, or by a name (the
// first port whose name contains it, ignoring case). Sending is cheap and
// does not allocate for messages of up to 3 bytes; incoming messages arrive on
// a thread of the OS's MIDI service through a plain function callback.

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace tracker::platform {

std::vector<std::string> midiOutputNames();
std::vector<std::string> midiInputNames();

// The index of the port matching `spec` (a number, or part of a name), or -1.
int findMidiPort(const std::vector<std::string>& names, const std::string& spec);

class MidiOut {
public:
    static std::unique_ptr<MidiOut> open(int index, std::string& error);
    ~MidiOut();
    MidiOut(const MidiOut&) = delete;
    MidiOut& operator=(const MidiOut&) = delete;

    void send(const std::uint8_t* bytes, std::size_t count) noexcept;
    const std::string& name() const noexcept { return name_; }

private:
    struct Impl;
    explicit MidiOut(std::unique_ptr<Impl> impl, std::string name);
    std::unique_ptr<Impl> impl_;
    std::string name_;
};

class MidiIn {
public:
    // Called on the MIDI service's thread with each incoming message (system
    // real-time messages such as clock are not filtered out).
    using Callback = void (*)(void* user, const std::uint8_t* bytes, std::size_t count);

    static std::unique_ptr<MidiIn> open(int index, Callback callback, void* user, std::string& error);
    ~MidiIn(); // closes the port: no callback runs after this returns
    MidiIn(const MidiIn&) = delete;
    MidiIn& operator=(const MidiIn&) = delete;

    const std::string& name() const noexcept { return name_; }

    struct Impl; // public so the RtMidi callback (a free function) can reach it

private:
    explicit MidiIn(std::unique_ptr<Impl> impl, std::string name);
    std::unique_ptr<Impl> impl_;
    std::string name_;
};

} // namespace tracker::platform
