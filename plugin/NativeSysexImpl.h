#pragma once
#include "NativeSysexPorts.h"
#include "SysexFrame.h"
#include "WorkerSignal.h"
#include "SysexFileReplay.h"
#include "SysexQueues.h"
#include "SysexTransfer.h"
#include <algorithm>
#include <cstring>
#include <mutex>
#include <optional>
#include <thread>
#include <utility>

namespace u220::ports {
using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;
using u220::sysex::fileQueueCapacity;
using u220::sysex::FileReplay;
using u220::sysex::OutputByte;
using u220::sysex::OutputFrame;
using u220::sysex::OutputQueue;
using u220::sysex::PacketQueue;
using u220::sysex::queueCapacity;
using u220::sysex::ReplayRequest;
constexpr auto deviceCheckInterval = 500ms;

enum class PortFault {
    none,
    worker,
    submission,
    open,
    disconnected,
    invalidFrame,
    queueOverflow,
    firmwareRejected,
    outputFrame
};

} // namespace u220::ports

struct NativeSysexPorts::Impl final : MidiSysexReceiver {
    using Clock = u220::ports::Clock;
    using PortFault = u220::ports::PortFault;
    using ReplayRequest = u220::ports::ReplayRequest;
    using OutputFrame = u220::ports::OutputFrame;
    using OutputQueue = u220::ports::OutputQueue;
    using FileReplay = u220::ports::FileReplay;
    using OutputByte = u220::ports::OutputByte;
    struct Controls {
        bool reconfigure = false, reset = false;
        juce::String input, output;
        std::uint64_t serial = 0;
        std::optional<ReplayRequest> replay;
    };

    struct Ports {
        std::unique_ptr<MidiInputConnection> input;
        std::unique_ptr<MidiOutputConnection> output;
        juce::String inputId, outputId;
        Clock::time_point nextCheck = Clock::now();
        Clock::time_point nextSend = Clock::now();
    };

    std::shared_ptr<MidiTransferBackend> backend;
    using InputQueue = u220::sysex::PacketQueue<u220::sysex::queueCapacity>;
    struct DirectQueues {
        InputQueue incoming, toAudio;
    };
    // Published once before opening the first port. Never reclaimed while readers run.
    std::unique_ptr<DirectQueues> direct;
    std::atomic<DirectQueues*> publishedDirect{nullptr};
    InputQueue fromHost;
    std::atomic<bool> forwarding{false};
    using ReplayQueue = u220::sysex::PacketQueue<u220::sysex::fileQueueCapacity>;
    static_assert(std::atomic<ReplayQueue*>::is_always_lock_free);
    // Allocate on the first valid replay. Its address stays stable for audio readers.
    std::unique_ptr<ReplayQueue> replayQueue;
    std::atomic<ReplayQueue*> fileInput{nullptr};
    OutputQueue outgoing;
    WorkerSignal* idleWake;
    u220::sysex::FileTransfer transferState;
    std::uint64_t replayId = 0; // Worker only.
    std::string fileStatus;     // Control mutex.
    std::atomic<bool> accepting{false}, outputReady{false};
    std::atomic<PortFault> inputFault{PortFault::none}, outputFault{PortFault::none};
    std::atomic<bool> safe{true}, replayWaiting{false};
    std::atomic<std::uint64_t> generation{0}, epoch{1}, inputEpoch{1}, hostReceived{0};
    mutable std::mutex mutex;
    WorkerSignal wake;
    View state;
    std::atomic<bool> directSelected{false};
    // Monotonic tickets prevent an old confirmation from accepting a later fault.
    std::atomic<std::uint64_t> interruptions{0}, acknowledged{0};
    std::atomic<std::uint64_t> submitted{0};
    juce::String wantedIn, wantedOut;
    std::uint64_t configuration = 0;
    bool changed = false, resetting = false, stopping = false;
    std::atomic<bool> captureIncomplete{false};
    std::vector<std::uint8_t> captured;
    std::optional<ReplayRequest> wantedFile;
    std::thread worker;

    explicit Impl(std::shared_ptr<MidiTransferBackend> b, WorkerSignal* idle)
        : backend(b ? std::move(b) : makeCoreMidiBackend()), idleWake(idle), worker([this] { run(); }) {}

    ~Impl() override {
        {
            std::lock_guard<std::mutex> lock(mutex);
            stopping = true;
        }
        wake.notify();
        worker.join();
    }

    void rejectInput(PortFault fault) noexcept;

    void failOutput(PortFault fault) noexcept;

    void receiveSysex(const std::uint8_t* bytes, std::size_t size) noexcept override;

    void rejectSysex() noexcept override;

    bool takeControls(Controls& controls);

    void stopInput(Ports& ports);

    void openInput(Ports& ports);

    void applyPortControls(const Controls& controls, Ports& ports, OutputFrame& frame, std::string& message);

    void checkDevices(Ports& ports);

    bool currentInput(const Packet& packet) const noexcept;

    void receiveDirect(std::uint64_t& received);

    bool currentOutput(const OutputByte& byte) const noexcept;

    void captureAndSend(const OutputByte& byte, const OutputFrame& frame, Ports& ports, std::uint64_t& sent);

    void drainOutput(Ports& ports, OutputFrame& frame, std::uint64_t& sent);

    void serviceReplay(FileReplay& replay, const std::optional<ReplayRequest>& request,
                       std::uint64_t activeGeneration, std::uint64_t& received);

    void updateView(const Ports& ports, const std::string& message, std::uint64_t received, std::uint64_t sent,
                    std::uint64_t filePackets);

    void waitForWork(const Ports& ports);

    std::uint64_t received = 0, sent = 0; // Worker lifetime, including port recovery.
    void run() noexcept;

    void servicePorts(Ports& ports);
};
