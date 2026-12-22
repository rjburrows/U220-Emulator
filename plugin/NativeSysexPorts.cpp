#include "NativeSysexImpl.h"

using namespace u220::ports;

NativeSysexPorts::NativeSysexPorts(std::shared_ptr<MidiTransferBackend> backend, WorkerSignal* idle)
    : impl(std::make_unique<Impl>(std::move(backend), idle)) {
}

NativeSysexPorts::~NativeSysexPorts() = default;

void NativeSysexPorts::configure(const juce::String& input, const juce::String& output) {
    {
        std::lock_guard<std::mutex> lock(impl->mutex);
        if (!impl->transferState.active.load() && inputInFlight()) ++impl->interruptions;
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

std::uint64_t NativeSysexPorts::interruption() const noexcept {
    const auto current = impl->interruptions.load();
    return current == impl->acknowledged.load() ? 0 : current;
}

bool NativeSysexPorts::acknowledgeInterruption(std::uint64_t ticket) noexcept {
    if (!ticket || inputInFlight() || interruption() != ticket) return false;
    auto old = impl->acknowledged.load();
    return old < ticket && impl->acknowledged.compare_exchange_strong(old, ticket);
}

void NativeSysexPorts::resetInput(bool stillSettling) {
    {
        std::lock_guard<std::mutex> lock(impl->mutex);
        if (stillSettling || inputInFlight()) ++impl->interruptions;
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
    if (inputInFlight()) ++impl->interruptions;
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
    if (!accepted && impl->transferState.active.load() == packet.epoch) ++impl->interruptions;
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
