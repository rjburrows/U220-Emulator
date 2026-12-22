#include "NativeSysexImpl.h"

using namespace u220::ports;

void NativeSysexPorts::Impl::rejectInput(PortFault fault) noexcept {
    auto clear = PortFault::none;
    if (inputFault.compare_exchange_strong(clear, fault, std::memory_order_acq_rel)) {
        ++interruptions;
        wake.notify();
    }
}

void NativeSysexPorts::Impl::receiveSysex(const std::uint8_t* bytes, std::size_t size) noexcept {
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

void NativeSysexPorts::Impl::rejectSysex() noexcept {
    if (accepting.load(std::memory_order_acquire)) rejectInput(PortFault::invalidFrame);
}

bool NativeSysexPorts::Impl::currentInput(const Packet& packet) const noexcept {
    return packet.generation && packet.generation == generation.load(std::memory_order_acquire) &&
           packet.epoch == inputEpoch.load(std::memory_order_acquire);
}

void NativeSysexPorts::Impl::receiveDirect(std::uint64_t& received) {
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

void NativeSysexPorts::Impl::serviceReplay(FileReplay& replay, const std::optional<ReplayRequest>& request,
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
