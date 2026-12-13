#include "MidiBackend.h"
#include "SysexFrame.h"
#include <utility>

#if JUCE_MAC
#include <CoreMIDI/CoreMIDI.h>
#endif

namespace {
#if JUCE_MAC
juce::String inputIdentifier(MIDIEndpointRef endpoint) {
    SInt32 id = 0;
    return MIDIObjectGetIntegerProperty(endpoint, kMIDIPropertyUniqueID, &id) == noErr ? juce::String(id)
                                                                                       : juce::String{};
}

unsigned inputGroups(MIDIEndpointRef endpoint) {
    if (__builtin_available(macOS 14.0, *)) {
        SInt32 bitmap = 0;
        if (MIDIObjectGetIntegerProperty(endpoint, kMIDIPropertyUMPActiveGroupBitmap, &bitmap) == noErr &&
            (bitmap & 0xffff))
            return unsigned(bitmap) & 0xffffu;
    }
    return 1;
}

struct EndpointAddress {
    MIDIEndpointRef endpoint = 0;
    unsigned group = 0;
};

EndpointAddress findEndpoint(const juce::String& id, bool input) {
    for (ItemCount i = 0, count = input ? MIDIGetNumberOfSources() : MIDIGetNumberOfDestinations(); i < count;
         ++i) {
        const auto endpoint = input ? MIDIGetSource(i) : MIDIGetDestination(i);
        if (!endpoint) continue;
        const auto identifier = inputIdentifier(endpoint);
        const auto groups = inputGroups(endpoint);
        for (unsigned group = 0; group < 16; ++group)
            if ((groups & (1u << group)) && identifier + ":" + juce::String(group) == id)
                return {endpoint, group};
    }
    return {};
}

struct InputState {
    InputState(MidiSysexReceiver& receiver, unsigned group) : receiver(receiver), group(group) {}
    MidiSysexReceiver& receiver;
    juce::SpinLock lock;
    bool active = false;
    const unsigned group;
    Sysex7Assembler frame;

    void receive(const MIDIEventList* list) noexcept {
        const juce::SpinLock::ScopedTryLockType guard(lock);
        if (!guard.isLocked() || !active) return;

        const auto* packet = list->packet;
        for (UInt32 i = 0; i < list->numPackets; ++i, packet = MIDIEventPacketNext(packet)) {
            // CoreMIDI may allocate more than the inline 64 words.
            const auto* words = packet->words;
            for (UInt32 j = 0; j < packet->wordCount;) {
                const auto first = words[j];
                const auto type = first >> 28;
                const auto width = juce::ump::Utils::getNumWordsForMessageType(first);
                if (width == 0 || width > packet->wordCount - j) {
                    receiver.rejectSysex();
                    return;
                }
                if (type == 3 && ((first >> 24) & 0xf) == group) {
                    const auto result =
                        frame.push((first >> 20) & 0xf, (first >> 16) & 0xf, first, words[j + 1]);
                    if (result == Sysex7Assembler::Result::invalid) {
                        receiver.rejectSysex();
                        return;
                    }
                    if (result == Sysex7Assembler::Result::complete)
                        receiver.receiveSysex(frame.bytes(), frame.size());
                }
                j += width;
            }
        }
    }
};

class CoreInput final : public MidiInputConnection {
public:
    CoreInput(EndpointAddress address, MidiSysexReceiver& receiver)
        : source(address.endpoint), state(std::make_shared<InputState>(receiver, address.group)) {}

    ~CoreInput() override { stop(); }

    bool start() override {
        if (MIDIClientCreate(CFSTR("U-220 SysEx"), nullptr, nullptr, &client) != noErr) return false;
        const auto callbackState = state;
        if (MIDIInputPortCreateWithProtocol(client, CFSTR("U-220 SysEx Input"), kMIDIProtocol_1_0, &port,
                                            ^(const MIDIEventList* list, void*) {
                                              if (list) callbackState->receive(list);
                                            }) != noErr)
            return false;
        {
            const juce::SpinLock::ScopedLockType guard(state->lock);
            state->active = true;
        }
        return MIDIPortConnectSource(port, source, nullptr) == noErr;
    }

    void stop() override {
        {
            const juce::SpinLock::ScopedLockType guard(state->lock);
            state->active = false;
        }
        if (port) MIDIPortDispose(std::exchange(port, 0));
        if (client) MIDIClientDispose(std::exchange(client, 0));
    }

private:
    MIDIEndpointRef source;
    std::shared_ptr<InputState> state;
    MIDIClientRef client = 0;
    MIDIPortRef port = 0;
};
#endif

#if JUCE_MAC
struct CoreOutput final : MidiOutputConnection {
    EndpointAddress destination;
    MIDIClientRef client = 0;
    MIDIPortRef port = 0;
    ~CoreOutput() override {
        if (port) MIDIPortDispose(port);
        if (client) MIDIClientDispose(client);
    }
    bool open(const juce::String& id) {
        destination = findEndpoint(id, false);
        return destination.endpoint &&
               MIDIClientCreate(CFSTR("U-220 SysEx"), nullptr, nullptr, &client) == noErr &&
               MIDIOutputPortCreate(client, CFSTR("U-220 SysEx Output"), &port) == noErr;
    }
    bool send(const juce::MidiMessage& message) override {
        alignas(MIDIEventList) std::array<std::uint8_t, 2048> storage{};
        auto* list = reinterpret_cast<MIDIEventList*>(storage.data());
        auto* packet = MIDIEventListInit(list, kMIDIProtocol_1_0);
        const bool packed = u220::sysex::encodePackets(
            message.getRawData(), message.getRawDataSize(), destination.group, [&](const auto& words) {
                packet = MIDIEventListAdd(list, storage.size(), packet, 0, words.size(), words.data());
                return packet != nullptr;
            });
        return packed && MIDISendEventList(port, destination.endpoint, list) == noErr;
    }
};
#else
struct CoreOutput final : MidiOutputConnection {
    std::unique_ptr<juce::MidiOutput> port;
    bool open(const juce::String& id) {
        port = juce::MidiOutput::openDevice(id);
        return bool(port);
    }
    bool send(const juce::MidiMessage& message) override {
        port->sendMessageNow(message);
        return true;
    }
};
#endif

struct CoreBackend final : MidiTransferBackend {
    bool available(const juce::String& id, bool input) override {
#if JUCE_MAC
        return findEndpoint(id, input).endpoint != 0;
#else
        if (input) return false;
        for (const auto& port : juce::MidiOutput::getAvailableDevices())
            if (port.identifier == id) return true;
        return false;
#endif
    }

    std::unique_ptr<MidiInputConnection> openInput(const juce::String& id,
                                                   MidiSysexReceiver& receiver) override {
#if JUCE_MAC
        if (const auto address = findEndpoint(id, true); address.endpoint)
            return std::make_unique<CoreInput>(address, receiver);
#endif
        return {};
    }

    std::unique_ptr<MidiOutputConnection> openOutput(const juce::String& id) override {
        auto output = std::make_unique<CoreOutput>();
        return output->open(id) ? std::move(output) : nullptr;
    }
};
} // namespace

static juce::Array<juce::MidiDeviceInfo> directPorts(bool input) {
    juce::Array<juce::MidiDeviceInfo> result;
#if JUCE_MAC
    for (ItemCount i = 0, count = input ? MIDIGetNumberOfSources() : MIDIGetNumberOfDestinations(); i < count;
         ++i) {
        const auto endpoint = input ? MIDIGetSource(i) : MIDIGetDestination(i);
        if (!endpoint) continue;
        auto id = inputIdentifier(endpoint);
        if (id.isEmpty()) continue;
        CFStringRef name = nullptr;
        const auto status = MIDIObjectGetStringProperty(endpoint, kMIDIPropertyDisplayName, &name);
        auto label = status == noErr && name ? juce::String::fromCFString(name)
                                             : juce::String(input ? "MIDI input " : "MIDI output ") + id;
        if (name) CFRelease(name);
        const auto groups = inputGroups(endpoint);
        for (unsigned group = 0; group < 16; ++group) {
            if (!(groups & (1u << group))) continue;
            auto groupLabel = groups == 1 ? label : label + " (Group " + juce::String(group + 1) + ")";
            result.add({std::move(groupLabel), id + ":" + juce::String(group)});
        }
    }
#else
    if (!input) return juce::MidiOutput::getAvailableDevices();
#endif
    return result;
}

juce::Array<juce::MidiDeviceInfo> directMidiInputs() {
    return directPorts(true);
}
juce::Array<juce::MidiDeviceInfo> directMidiOutputs() {
    return directPorts(false);
}

std::shared_ptr<MidiTransferBackend> makeCoreMidiBackend() {
    return std::make_shared<CoreBackend>();
}
