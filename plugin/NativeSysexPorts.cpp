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

namespace {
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

const char* inputFailure(PortFault fault) noexcept {
    switch (fault) {
    case PortFault::worker:
        return "MIDI worker failed. Reselect ports and retry the transfer.";
    case PortFault::open:
        return "Could not open the selected MIDI input. Check the port and reset input.";
    case PortFault::disconnected:
        return "MIDI input disconnected. Reconnect it and reset input.";
    case PortFault::invalidFrame:
        return "Malformed or oversized SysEx input. Reset input and resend the complete transfer.";
    case PortFault::queueOverflow:
        return "SysEx input queue overflow. Reset input and resend the complete transfer.";
    case PortFault::firmwareRejected:
        return "Firmware input queue rejected the SysEx packet. Reset input and resend the complete transfer.";
    default:
        return "";
    }
}

const char* outputFailure(PortFault fault) noexcept {
    switch (fault) {
    case PortFault::submission:
        return "MIDI submission failed. Check the connection and reselect output.";
    case PortFault::worker:
        return "MIDI output stopped.";
    case PortFault::open:
        return "Could not open the selected MIDI output. Check and reselect the port.";
    case PortFault::disconnected:
        return "MIDI output disconnected. Reconnect and reselect it before another dump.";
    case PortFault::queueOverflow:
        return "SysEx output queue overflow. Reselect output before another dump.";
    case PortFault::outputFrame:
        return "Firmware SysEx output exceeded the frame limit. Reselect output before another dump.";
    default:
        return "";
    }
}

} // namespace

struct NativeSysexPorts::Impl final : MidiSysexReceiver {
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
    using InputQueue = PacketQueue<queueCapacity>;
    struct DirectQueues {
        InputQueue incoming, toAudio;
    };
    // Published once before opening the first port. Never reclaimed while readers run.
    std::unique_ptr<DirectQueues> direct;
    std::atomic<DirectQueues*> publishedDirect{nullptr};
    InputQueue fromHost;
    std::atomic<bool> forwarding{false};
    using ReplayQueue = PacketQueue<fileQueueCapacity>;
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

    void rejectInput(PortFault fault) noexcept {
        auto clear = PortFault::none;
        if (inputFault.compare_exchange_strong(clear, fault, std::memory_order_acq_rel)) wake.notify();
    }

    void failOutput(PortFault fault) noexcept {
        if (fault == PortFault::queueOverflow || fault == PortFault::outputFrame) captureIncomplete.store(true);
        outputReady.store(false);
        auto clear = PortFault::none;
        if (outputFault.compare_exchange_strong(clear, fault, std::memory_order_acq_rel)) wake.notify();
    }

    void receiveSysex(const std::uint8_t* bytes, std::size_t size) noexcept override {
        if (!accepting.load(std::memory_order_acquire) || transferState.active.load() ||
            inputFault.load() != PortFault::none)
            return;
        Packet packet;
        if (size < 2 || size > packet.bytes.size()) {
            rejectInput(PortFault::invalidFrame);
            return;
        }
        packet.size = unsigned(size);
        packet.generation = generation.load(std::memory_order_acquire);
        packet.epoch = inputEpoch.load(std::memory_order_acquire);
        if (!packet.generation) return;
        std::memcpy(packet.bytes.data(), bytes, packet.size);
        if (direct->incoming.push(packet))
            wake.notify();
        else
            rejectInput(PortFault::queueOverflow);
    }

    void rejectSysex() noexcept override {
        if (accepting.load(std::memory_order_acquire)) rejectInput(PortFault::invalidFrame);
    }

    bool takeControls(Controls& controls) {
        std::lock_guard<std::mutex> lock(mutex);
        if (stopping) return false;
        controls.reconfigure = std::exchange(changed, false);
        controls.reset = std::exchange(resetting, false);
        controls.input = wantedIn;
        controls.output = wantedOut;
        controls.serial = configuration;
        controls.replay = std::exchange(wantedFile, std::nullopt);
        return true;
    }

    void stopInput(Ports& ports) {
        accepting.store(false, std::memory_order_release);
        if (ports.input) ports.input->stop();
        ports.input.reset();
        if (direct) direct->incoming.clearStopped();
    }

    void openInput(Ports& ports) {
        if (ports.inputId.isNotEmpty()) {
            if (!direct) {
                direct = std::make_unique<DirectQueues>();
                publishedDirect.store(direct.get(), std::memory_order_release);
            }
            ports.input = backend->openInput(ports.inputId, *this);
            if (!ports.input) inputFault.store(PortFault::open);
        }
    }

    void applyPortControls(const Controls& controls, Ports& ports, OutputFrame& frame, std::string& message) {
        if (!controls.reconfigure && !controls.reset) return;
        stopInput(ports);
        inputFault.store(PortFault::none);

        if (controls.reconfigure) {
            outputReady.store(false, std::memory_order_release);
            ports.output.reset();
            outputFault.store(PortFault::none);
            frame.clear();
            ports.nextSend = Clock::now();
            ports.inputId = controls.input;
            ports.outputId = controls.output;
        }

        openInput(ports);
        if (controls.reconfigure && ports.outputId.isNotEmpty()) {
            ports.output = backend->openOutput(ports.outputId);
            if (!ports.output) outputFault.store(PortFault::open);
        }

        // Device calls can block. Commit the result under the control mutex
        // only after the driver returns and only for the current request.
        if (ports.input && !ports.input->start()) {
            stopInput(ports);
            inputFault.store(PortFault::open);
        }
        {
            std::lock_guard<std::mutex> lock(mutex);
            if (controls.serial == configuration) {
                accepting.store(bool(ports.input), std::memory_order_release);
                if (controls.reconfigure) outputReady.store(bool(ports.output), std::memory_order_release);
            }
        }
        ports.nextCheck = Clock::now() + deviceCheckInterval;
        if (controls.reconfigure)
            message = (inputFault.load() != PortFault::none) || (outputFault.load() != PortFault::none)
                          ? "Could not open a selected MIDI port."
                          : "Ports ready. Use the original U-220 SysEx/bulk-dump menus.";
        else
            message = "Input reset. Replay the complete transfer.";
    }

    void checkDevices(Ports& ports) {
        if ((!ports.input && !ports.output) || Clock::now() < ports.nextCheck) return;
        ports.nextCheck = Clock::now() + deviceCheckInterval;
        if (ports.input && !backend->available(ports.inputId, true)) {
            stopInput(ports);
            rejectInput(PortFault::disconnected);
        }
        if (ports.output && !backend->available(ports.outputId, false)) {
            outputReady.store(false);
            ports.output.reset();
            failOutput(PortFault::disconnected);
        }
    }

    bool currentInput(const Packet& packet) const noexcept {
        return packet.generation && packet.generation == generation.load(std::memory_order_acquire) &&
               packet.epoch == inputEpoch.load(std::memory_order_acquire);
    }

    void receiveDirect(std::uint64_t& received) {
        if (!direct || direct->incoming.empty()) return;
        forwarding.store(true);
        const juce::ScopeGuard done([this] { forwarding.store(false); });
        Packet packet;
        for (unsigned i = 0; direct && i < queueCapacity && direct->incoming.pop(packet); ++i) {
            if (transferState.active.load() || inputFault.load() != PortFault::none || !currentInput(packet))
                continue;
            if (!direct->toAudio.push(packet)) {
                rejectInput(PortFault::queueOverflow);
                break;
            }
            ++received;
            if (idleWake) idleWake->notify();
        }
    }

    bool currentOutput(const OutputByte& byte) const noexcept {
        return byte.generation && byte.generation == generation.load(std::memory_order_acquire) &&
               byte.epoch == epoch.load(std::memory_order_acquire);
    }

    void captureAndSend(const OutputByte& byte, const OutputFrame& frame, Ports& ports, std::uint64_t& sent) {
        // Only the worker owns the port. An in-flight driver call may finish
        // while a new selection is queued on the UI thread.
        {
            std::lock_guard<std::mutex> lock(mutex);
            if (!currentOutput(byte)) return;
            if (!captureIncomplete.load()) {
                if (captured.size() + frame.size <= u220::sysex::transferLimit)
                    captured.insert(captured.end(), frame.bytes.begin(), frame.bytes.begin() + frame.size);
                else
                    captureIncomplete.store(true);
            }
        }
        if (ports.output && outputReady.load() && currentOutput(byte)) {
            if (!ports.output->send(juce::MidiMessage(frame.bytes.data(), int(frame.size)))) {
                failOutput(PortFault::submission);
                ports.output.reset();
                return;
            }
            ++sent;
            ports.nextSend =
                Clock::now() +
                std::chrono::microseconds(u220::sysex::transmissionUs(frame.bytes.data(), frame.size, true));
        }
    }

    void drainOutput(Ports& ports, OutputFrame& frame, std::uint64_t& sent) {
        OutputByte byte;
        for (unsigned i = 0; i < 4096; ++i) {
            if (ports.output && outputReady.load() && Clock::now() < ports.nextSend) break;
            if (!outgoing.pop(byte)) break;
            if ((outputFault.load() != PortFault::none) || !currentOutput(byte)) {
                frame.clear();
                continue;
            }
            switch (frame.append(byte)) {
            case OutputFrame::Result::partial:
                break;
            case OutputFrame::Result::overflow:
                failOutput(PortFault::outputFrame);
                return;
            case OutputFrame::Result::complete:
                captureAndSend(byte, frame, ports, sent);
                frame.clear();
                break;
            }
        }
    }

    void serviceReplay(FileReplay& replay, const std::optional<ReplayRequest>& request,
                       std::uint64_t activeGeneration, std::uint64_t& received) {
        if (request && request->epoch == transferState.active.load()) {
            replayId = request->epoch;
            auto status = replay.load(*request);
            std::lock_guard<std::mutex> lock(mutex);
            if (transferState.active.load() == replayId) {
                fileStatus = status;
                if (!replay.active()) transferState.active.store(0);
            }
        }

        const auto transfer = transferState.active.load();
        if (!transfer || replayId != transfer) {
            replay.cancel();
            replayWaiting.store(false);
            return;
        }
        const bool cancelled = !replay.matches(activeGeneration, transfer);
        const bool failed = transferState.failed.load() == transfer;
        const bool finished = transferState.finished.load() == transfer;
        if (cancelled || failed || finished) {
            replay.cancel();
            replayWaiting.store(false);
            std::lock_guard<std::mutex> lock(mutex);
            if (transferState.active.load() == transfer) {
                fileStatus = cancelled ? "SysEx file cancelled after firmware changed."
                             : failed  ? "Firmware input rejected the SysEx file. Replay the complete transfer."
                                       : "SysEx file delivered to the firmware input.";
                transferState.active.store(0);
            }
            return;
        }

        replayWaiting.store(replay.active(), std::memory_order_release);
        const auto previouslyQueued = replay.packets;
        if (replay.active()) {
            if (!replayQueue) {
                replayQueue = std::make_unique<ReplayQueue>();
                fileInput.store(replayQueue.get(), std::memory_order_release);
            }
            replay.feed([this](const Packet& packet) { return replayQueue->push(packet); });
        }
        received += replay.packets - previouslyQueued;
        if (replay.packets != previouslyQueued && idleWake) idleWake->notify();
        if (!replay.active()) replayWaiting.store(false, std::memory_order_release);
        if (!previouslyQueued && replay.packets) {
            std::lock_guard<std::mutex> lock(mutex);
            if (transferState.active.load() == transfer) fileStatus = "Delivering SysEx file to firmware.";
        }
    }

    void updateView(const Ports& ports, const std::string& message, std::uint64_t received, std::uint64_t sent,
                    std::uint64_t filePackets) {
        std::lock_guard<std::mutex> lock(mutex);
        const auto input = inputFault.load();
        const auto output = outputFault.load();
        std::string status;
        if (input != PortFault::none) status = inputFailure(input);
        if (output != PortFault::none) {
            if (!status.empty()) status += " ";
            status += outputFailure(output);
        }
        if (changed)
            status = "Switching MIDI ports...";
        else if (status.empty())
            status = message;
        if (captureIncomplete.load()) status += " Capture incomplete. Export the partial capture or clear it.";
        state = {wantedIn,
                 wantedOut,
                 std::move(status),
                 bool(ports.input) && accepting.load() && !changed,
                 bool(ports.output) && outputReady.load() && !changed,
                 input != PortFault::none,
                 output != PortFault::none,
                 received,
                 sent,
                 filePackets,
                 captured.size(),
                 std::uint32_t(transferState.progress.load()),
                 fileStatus,
                 transferState.active.load() != 0};
    }

    void waitForWork(const Ports& ports) {
        auto deadline = Clock::time_point::max();
        if (ports.input || ports.output) deadline = ports.nextCheck;
        if (direct && !direct->incoming.empty()) deadline = Clock::now();
        if (!outgoing.empty()) {
            const auto ready = ports.output && outputReady.load() ? ports.nextSend : Clock::now();
            deadline = std::min(deadline, ready);
        }
        if (deadline == Clock::time_point::max())
            wake.wait();
        else if (deadline > Clock::now())
            wake.waitUntil(deadline);
    }

    std::uint64_t received = 0, sent = 0; // Worker lifetime, including port recovery.
    void run() noexcept {
        for (;;) {
            Ports ports;
            try {
                servicePorts(ports);
                return;
            } catch (...) {
                // Never unwind into the DAW. Quiesce callbacks before releasing their queues.
                accepting.store(false);
                outputReady.store(false);
                try {
                    stopInput(ports);
                } catch (...) {
                    ports.input.reset();
                }
                ports.output.reset();
                std::lock_guard<std::mutex> lock(mutex);
                if (stopping) return;
                epoch.fetch_add(1);
                inputEpoch.fetch_add(1);
                inputFault.store(PortFault::worker);
                outputFault.store(PortFault::worker);
                replayWaiting.store(false);
                transferState.active.store(0);
                wantedFile.reset();
                fileStatus.clear();
                captureIncomplete.store(true);
                state.inputOpen = state.outputOpen = false;
                state.inputError = state.outputError = true;
                try {
                    state.message = inputFailure(PortFault::worker);
                } catch (...) {
                }
            }
            wake.wait();
        }
    }

    void servicePorts(Ports& ports) {
        FileReplay replay;
        OutputFrame frame;
        std::uint64_t lastGeneration = 0;
        std::string message = "Select direct SysEx ports, then use the native U-220 menus.";

        for (;;) {
            Controls controls;
            if (!takeControls(controls)) break;
            applyPortControls(controls, ports, frame, message);
            checkDevices(ports);

            const auto activeGeneration = generation.load(std::memory_order_acquire);
            if (activeGeneration != lastGeneration) {
                frame.clear();
                lastGeneration = activeGeneration;
                ports.nextSend = Clock::now();
            }

            serviceReplay(replay, controls.replay, activeGeneration, received);

            receiveDirect(received);
            drainOutput(ports, frame, sent);
            updateView(ports, message, received, sent, replay.packets);
            waitForWork(ports);
        }
        stopInput(ports);
        outputReady.store(false);
    }
};

NativeSysexPorts::NativeSysexPorts(std::shared_ptr<MidiTransferBackend> backend, WorkerSignal* idle)
    : impl(std::make_unique<Impl>(std::move(backend), idle)) {
}

NativeSysexPorts::~NativeSysexPorts() = default;

void NativeSysexPorts::configure(const juce::String& input, const juce::String& output) {
    {
        std::lock_guard<std::mutex> lock(impl->mutex);
        impl->wantedIn = input;
        // Selection takes precedence even while the worker opens or reconnects the port.
        impl->directSelected.store(input.isNotEmpty(), std::memory_order_release);
        impl->wantedOut = output;
        impl->changed = true;
        ++impl->configuration;
        impl->accepting.store(false);
        impl->outputReady.store(false);
        impl->epoch.fetch_add(1);
        impl->inputEpoch.fetch_add(1);
        impl->state.input = input;
        impl->state.output = output;
        impl->state.inputOpen = impl->state.outputOpen = false;
        impl->state.message = "Switching MIDI ports...";
    }
    impl->wake.notify();
}

bool NativeSysexPorts::directInputSelected() const noexcept {
    return impl->directSelected.load(std::memory_order_acquire);
}

void NativeSysexPorts::resetInput() {
    {
        std::lock_guard<std::mutex> lock(impl->mutex);
        impl->resetting = true;
        if (impl->transferState.active.exchange(0)) impl->fileStatus = "SysEx file cancelled by Reset input.";
        impl->accepting.store(false);
        impl->inputEpoch.fetch_add(1);
    }
    impl->wake.notify();
}

void NativeSysexPorts::setSafePacing(bool value) noexcept {
    impl->safe.store(value);
}
bool NativeSysexPorts::safePacing() const noexcept {
    return impl->safe.load();
}

NativeSysexPorts::View NativeSysexPorts::view() const {
    std::lock_guard<std::mutex> lock(impl->mutex);
    auto result = impl->state;
    result.captureIncomplete = impl->captureIncomplete.load();
    result.captureBytes = impl->captured.size();
    result.fileActive = impl->transferState.active.load() != 0;
    result.fileStatus = impl->fileStatus;
    result.fileDelivered = std::uint32_t(impl->transferState.progress.load());
    result.submitted = impl->submitted.load(std::memory_order_relaxed);
    result.received += impl->hostReceived.load(std::memory_order_relaxed);
    return result;
}

void NativeSysexPorts::audioGeneration(std::uint64_t value) noexcept {
    if (impl->generation.load(std::memory_order_relaxed) == value) return;
    impl->generation.store(value, std::memory_order_release);
    impl->epoch.fetch_add(1, std::memory_order_acq_rel);
    impl->inputEpoch.fetch_add(1, std::memory_order_acq_rel);
    impl->wake.notify();
}

bool NativeSysexPorts::inputInFlight() const noexcept {
    const auto* direct = impl->publishedDirect.load(std::memory_order_acquire);
    return impl->transferState.active.load() || (direct && !direct->incoming.empty()) ||
           impl->forwarding.load() || hasPendingInput();
}

bool NativeSysexPorts::hasPendingInput() const noexcept {
    const auto* file = impl->fileInput.load(std::memory_order_acquire);
    const auto* direct = impl->publishedDirect.load(std::memory_order_acquire);
    return (file && !file->empty()) ||
           (!impl->transferState.active.load() && impl->inputFault.load() == PortFault::none &&
            (!impl->fromHost.empty() || (direct && !direct->toAudio.empty())));
}

bool NativeSysexPorts::popInput(Packet& packet) noexcept {
    // Leave excess stale packets for later callbacks. Never drain an entire
    // cancelled live transfer in one real-time call.
    constexpr unsigned staleScanLimit = 16;
    const auto transfer = impl->transferState.active.load(std::memory_order_acquire);
    auto* file = impl->fileInput.load(std::memory_order_acquire);
    for (unsigned i = 0; file && i < fileQueueCapacity && file->pop(packet); ++i) {
        if (impl->replayWaiting.load(std::memory_order_acquire)) impl->wake.notify();
        if (transfer && packet.epoch == impl->transferState.active.load() &&
            packet.epoch != impl->transferState.failed.load() && packet.generation == impl->generation.load())
            return true;
    }
    if (transfer || impl->inputFault.load(std::memory_order_acquire) != PortFault::none) return false;
    for (unsigned i = 0; i < staleScanLimit && impl->fromHost.pop(packet); ++i)
        if (impl->currentInput(packet)) return true;
    auto* direct = impl->publishedDirect.load(std::memory_order_acquire);
    for (unsigned i = 0; direct && i < staleScanLimit && direct->toAudio.pop(packet); ++i) {
        if (impl->replayWaiting.load(std::memory_order_acquire)) impl->wake.notify();
        if (impl->currentInput(packet)) return true;
    }
    return false;
}

bool NativeSysexPorts::hostInput(const std::uint8_t* bytes, unsigned size) noexcept {
    if (impl->inputFault.load() != PortFault::none) return false;
    Packet packet;
    packet.generation = impl->generation.load(std::memory_order_acquire);
    if (!packet.generation) return false;
    if (!u220::sysex::validFrame(bytes, size)) {
        impl->rejectInput(PortFault::invalidFrame);
        return false;
    }
    if (impl->transferState.active.load()) return false;
    packet.size = size;
    packet.epoch = impl->inputEpoch.load(std::memory_order_acquire);
    std::memcpy(packet.bytes.data(), bytes, size);
    if (!impl->fromHost.push(packet)) {
        impl->rejectInput(PortFault::queueOverflow);
        return false;
    }
    impl->hostReceived.fetch_add(1, std::memory_order_relaxed);
    return true;
}

void NativeSysexPorts::outputByte(std::uint8_t byte, std::uint64_t generation) noexcept {
    outputBytes(&byte, 1, generation);
}

void NativeSysexPorts::outputBytes(const std::uint8_t* bytes, std::size_t count,
                                   std::uint64_t generation) noexcept {
    if (!count || !generation || impl->outputFault.load(std::memory_order_acquire) != PortFault::none) return;
    if (!impl->outgoing.push(bytes, count, {generation, impl->epoch.load(std::memory_order_acquire)}))
        impl->failOutput(PortFault::queueOverflow);
    else
        impl->wake.notify();
}

void NativeSysexPorts::finishInput(const Packet& packet, bool accepted) noexcept {
    if (accepted) impl->submitted.fetch_add(1, std::memory_order_relaxed);
    if (!packet.file) {
        if (!accepted) impl->rejectInput(PortFault::firmwareRejected);
        return;
    }
    if (impl->transferState.finish(packet.epoch, accepted, packet.last)) impl->wake.notify();
}

void NativeSysexPorts::outputOverflow() noexcept {
    impl->failOutput(PortFault::queueOverflow);
}

NativeSysexPorts::Capture NativeSysexPorts::captureSnapshot() const {
    std::lock_guard<std::mutex> lock(impl->mutex);
    return {impl->captured, impl->captureIncomplete.load()};
}

void NativeSysexPorts::clearCapture() {
    {
        std::lock_guard<std::mutex> lock(impl->mutex);
        std::vector<std::uint8_t>().swap(impl->captured);
        impl->captureIncomplete.store(false);
        impl->state.captureBytes = 0;
    }
    impl->wake.notify();
}

void NativeSysexPorts::importFile(juce::File file) {
    {
        std::lock_guard<std::mutex> lock(impl->mutex);
        if (impl->transferState.active.load()) {
            impl->fileStatus =
                "A SysEx file is already in progress. Finish it or reset input before loading another.";
            return;
        }
        const auto id = impl->transferState.prepare();
        impl->state.filePackets = 0;
        impl->inputEpoch.fetch_add(1); // Exclude older live packets from the file transfer.
        impl->fileStatus = "SysEx file queued.";
        impl->wantedFile = ReplayRequest{std::move(file), impl->generation.load(), id};
        impl->transferState.active.store(id);
    }
    impl->wake.notify();
}
