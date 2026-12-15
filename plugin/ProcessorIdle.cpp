#include "Processor.h"
#include <chrono>
namespace {
using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;
constexpr auto idleQuantum = 10ms;
constexpr auto panelTail = 1s;
constexpr auto midiTail = 500ms;
}
bool Processor::hasIdleWork() const noexcept {
    return session.needsFirmwareService() || sysexPorts.hasPendingInput() || audition.load() ||
           pendingFirmwareTail.load(std::memory_order_relaxed);
}

void Processor::releaseCompletedRestore() {
    const auto adopted = cleanupGeneration.exchange(0, std::memory_order_acquire);
    if (!adopted) return;
    // Never destroy the serialized state or SRAM allocation on the audio thread.
    std::lock_guard<std::mutex> lock(mutex);
    if (!pendingRestore || adopted < pendingRestore->generation || hasUnresolvedRestore()) return;
    SoundSource current;
    if (session.soundSource(current) && current.generation >= adopted) pendingRestore.reset();
}

void Processor::idleLoop() {
    auto serviceUntil = Clock::time_point::min();
    auto nextSlice = Clock::now();
    while (!stopIdle.load(std::memory_order_relaxed)) {
        releaseCompletedRestore();
        const auto now = Clock::now();
        if (!hasIdleWork() && now >= serviceUntil) {
            idleWake.wait();
            continue;
        }
        const auto last = lastHostBlock.load(std::memory_order_acquire);
        const auto threshold = idleThresholdMs.load();
        const auto idleAt = Clock::time_point(std::chrono::milliseconds(last + threshold));
        if (now < idleAt || now < nextSlice) {
            idleWake.waitUntil(std::max(idleAt, nextSlice));
            continue;
        }
        if (hasIdleWork())
            serviceUntil = std::max(serviceUntil, now + midiTail);
        nextSlice = now + idleQuantum;
        int remaining = 0;
        do {
            if (hostWaiting.load(std::memory_order_acquire)) break;
            std::unique_lock<std::mutex> lock(firmwareMutex, std::try_to_lock);
            if (!lock || hostWaiting.load(std::memory_order_acquire) ||
                Clock::now() < Clock::time_point(std::chrono::milliseconds(lastHostBlock.load() + threshold)))
                break;
            if (!remaining) remaining = int(hostRate / 100.);
            const int count = std::min(remaining, idleSliceFrames);
            // A tap can arrive between two slices of the same quantum.
            if (session.needsFirmwareService()) serviceUntil = now + panelTail;
            if (!beginFirmwareBlock()) break;
            if (!audioGeneration) break;
            juce::ScopedNoDenormals noDenormals;
            RenderBlock block;
            renderUntil(block, count);
            finishFirmwareBlock(block, count);
            if (pendingFirmwareTail.load(std::memory_order_relaxed))
                serviceUntil = std::max(serviceUntil, now + midiTail);
            remaining -= count;
        } while (remaining > 0 && !stopIdle.load(std::memory_order_relaxed));
    }
}
