#pragma once
#include "MidiBackend.h"
#include "WorkerSignal.h"
#include "Sysex7Assembler.h"
#include <array>
#include <vector>
#include <cstdint>
#include <memory>

// Selected ports persist for this processor instance; the original live CPU
// receives live and replayed bytes and generates every response and dump.
class NativeSysexPorts {
public:
    struct Packet {
        std::array<std::uint8_t, Sysex7Assembler::maxFrameSize> bytes{};
        unsigned size = 0;
        std::uint64_t generation = 0, epoch = 0;
        bool file = false, last = false;
    };
    struct View {
        juce::String input, output;
        std::string message = "Select direct SysEx ports, then use the native U-220 menus.";
        bool inputOpen = false, outputOpen = false, inputError = false, outputError = false;
        std::uint64_t received = 0, sent = 0, filePackets = 0;
        std::size_t captureBytes = 0;
        std::uint64_t fileDelivered = 0;
        std::string fileStatus;
        bool fileActive = false, captureIncomplete = false;
        std::uint64_t submitted = 0;
    };
    struct Capture {
        std::vector<std::uint8_t> bytes;
        bool incomplete;
    };
    explicit NativeSysexPorts(std::shared_ptr<MidiTransferBackend> backend = {}, WorkerSignal* idle = nullptr);
    ~NativeSysexPorts();
    void configure(const juce::String& input, const juce::String& output);
    bool directInputSelected() const noexcept;
    void resetInput(bool stillSettling = false);
    std::uint64_t interruption() const noexcept;
    bool acknowledgeInterruption(std::uint64_t ticket) noexcept;
    void setSafePacing(bool) noexcept;
    bool safePacing() const noexcept;
    View view() const;
    bool inputInFlight() const noexcept;
    void audioGeneration(std::uint64_t) noexcept;
    bool popInput(Packet&) noexcept;
    bool hostInput(const std::uint8_t*, unsigned) noexcept;
    bool hasPendingInput() const noexcept;
    void outputByte(std::uint8_t, std::uint64_t) noexcept;
    void outputBytes(const std::uint8_t*, std::size_t, std::uint64_t) noexcept;
    void finishInput(const Packet&, bool accepted) noexcept;
    void outputOverflow() noexcept;
    Capture captureSnapshot() const;
    std::vector<std::uint8_t> capture() const { return captureSnapshot().bytes; }
    void clearCapture();
    void importFile(juce::File);

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
