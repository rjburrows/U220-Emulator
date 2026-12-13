#pragma once

#include <juce_audio_devices/juce_audio_devices.h>

struct MidiSysexReceiver {
    virtual ~MidiSysexReceiver() = default;
    virtual void receiveSysex(const std::uint8_t*, std::size_t) noexcept = 0;
    virtual void rejectSysex() noexcept = 0;
};

struct MidiInputConnection {
    virtual ~MidiInputConnection() = default;
    virtual bool start() = 0;
    virtual void stop() = 0;
};

struct MidiOutputConnection {
    virtual ~MidiOutputConnection() = default;
    // Success means submitted to the OS, not acknowledged by the device.
    virtual bool send(const juce::MidiMessage&) = 0;
};

struct MidiTransferBackend {
    virtual ~MidiTransferBackend() = default;
    virtual bool available(const juce::String&, bool input) = 0;
    virtual std::unique_ptr<MidiInputConnection> openInput(const juce::String&, MidiSysexReceiver&) = 0;
    virtual std::unique_ptr<MidiOutputConnection> openOutput(const juce::String&) = 0;
};

juce::Array<juce::MidiDeviceInfo> directMidiInputs();
juce::Array<juce::MidiDeviceInfo> directMidiOutputs();
std::shared_ptr<MidiTransferBackend> makeCoreMidiBackend();
