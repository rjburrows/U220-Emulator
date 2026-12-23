#include "Processor.h"
#include <chrono>
namespace {
using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;
// Keep short host deadlines from coinciding with long bursts of idle work.
constexpr auto idleQuantum = 5ms;
constexpr auto panelTail = 1s;
constexpr auto midiTail = 500ms;
}
bool Processor::hasIdleWork() const noexcept {
    // A replacement engine must still be adopted after a fault. Pending
    // packets alone must not keep waking an engine that cannot receive them.
    if (session.needsFirmwareService()) return true;
    if (!session.loaded.load() || session.fault.load()) return false;
    return sysexPorts.hasPendingInput() || audition.load() ||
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
    double fractionalFrames = 0;
    while (!stopIdle.load(std::memory_order_relaxed)) {
        releaseCompletedRestore();
        const auto now = Clock::now();
        const bool work = hasIdleWork();
        if (!work && (!session.loaded.load() || session.fault.load() || now >= serviceUntil)) {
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
        if (work)
            serviceUntil = std::max(serviceUntil, now + midiTail);
        nextSlice = now + idleQuantum;
        int remaining = 0;
        bool releaseTap = false;
        do {
            if (hostWaiting.load(std::memory_order_acquire)) break;
            std::unique_lock<std::mutex> lock(firmwareMutex, std::try_to_lock);
            // A completed callback or rate change invalidates this entire quantum.
            if (!lock || hostWaiting.load(std::memory_order_acquire) ||
                lastHostBlock.load(std::memory_order_acquire) != last)
                break;
            const bool first = remaining == 0;
            if (first) {
                const auto exact = hostRate * idleQuantum.count() / 1000. + fractionalFrames;
                remaining = int(exact);
                fractionalFrames = exact - remaining;
            }
            // Short slices near a likely restart, then amortise lock and
            // bookkeeping costs during sustained background transfers.
            const int count = std::min(remaining, serviceFrames(idleSliceFrames, now >= idleAt + 1s));
            // A tap can arrive between two slices of the same quantum.
            const bool input = session.needsFirmwareService();
            if (input) serviceUntil = now + panelTail;
            if ((first || input || releaseTap || audition.load() || midiRecovery != MidiRecovery::none) &&
                !beginFirmwareBlock()) break;
            releaseTap = input;
            if (!audioGeneration || session.fault.load()) break;
            juce::ScopedNoDenormals noDenormals;
            RenderBlock block;
            renderUntil(block, count);
            // Give the host a chance to take ownership after each short slice.
            // Publish stable display/SRAM once per quantum, or immediately for a handoff.
            finishFirmwareBlock(block, count, remaining == count || hostWaiting.load() || input);
            lock.unlock();
            if (pendingFirmwareTail.load(std::memory_order_relaxed))
                serviceUntil = std::max(serviceUntil, now + midiTail);
            remaining -= count;
        } while (remaining > 0 && !stopIdle.load(std::memory_order_relaxed));
    }
}
