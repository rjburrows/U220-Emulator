#include "midi_limits.h"
#include "Processor.h"
#include "SysexFrame.h"
#include <algorithm>
#include <cmath>
namespace {
constexpr unsigned hostEventLimit = 512;

// Host events are complete messages. Reject truncated messages, running-status
// fragments and status bytes embedded in data before they reach the UART.
bool validShortMessage(const std::uint8_t* data, int size) noexcept {
    if (size < 1 || size > 3 || data[0] < 0x80 || data[0] == 0xf0 || data[0] == 0xf7) return false;
    if (juce::MidiMessage::getMessageLengthFromFirstByte(data[0]) != size) return false;
    return (size < 2 || data[1] < 0x80) && (size < 3 || data[2] < 0x80);
}

using Clock = std::chrono::steady_clock;

std::int64_t clockMs() noexcept {
    return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now().time_since_epoch()).count();
}
} // namespace
void Processor::enableIdleService() {
    if (idleWorker.joinable()) return;
    lastHostBlock.store(clockMs());
    idleWorker = std::thread([this] { idleLoop(); });
    idleEnabled.store(true);
}

int Processor::idleSliceSize(int hostFrames) noexcept {
    return hostFrames > 0 ? std::clamp(hostFrames / 16, 2, maxIdleSliceFrames) : maxIdleSliceFrames;
}

void Processor::prepareToPlay(double rate, int maximumBlockSize) {
    std::lock_guard<std::mutex> lock(firmwareMutex);
    const bool supported = u220::supportedSampleRate(rate);
    if (supported) {
        if (auditionRemaining > 0) auditionRemaining = int(std::ceil(auditionRemaining * rate / hostRate));
        if (sysexRemaining > 0) sysexRemaining = int(std::ceil(sysexRemaining * rate / hostRate));
        // One denotes an elapsed settling window pending a successful publication.
        if (quietFrames > 1) quietFrames = std::max(2, int(std::ceil(quietFrames * rate / hostRate)));
        hostRate = rate;
        // Yield firmware ownership sooner when the DAW has a short audio deadline.
        idleSliceFrames = idleSliceSize(maximumBlockSize);
        const auto duration = std::int64_t(std::ceil(2000. * std::max(0, maximumBlockSize) / rate));
        idleThresholdMs.store(std::max<std::int64_t>(250, duration));
        lastHostBlock.store(clockMs());
    }
    diagnosticRateHz.store(supported ? juce::roundToInt(rate) : 0);
    diagnosticBlockSize.store(std::max(0, maximumBlockSize));
    hostRateSupported.store(supported);
    idleWake.notify();
}

void Processor::releaseResources() {
    std::lock_guard<std::mutex> lock(firmwareMutex);
    if (auditionRemaining >= 0) stopAudition();
    audition.store(false);
    if (!idleEnabled.load()) {
        sysexPorts.audioGeneration(0);
        sysexRemaining = 0;
    }
}

void Processor::beginAudioBlock() noexcept {
    if (const float restored = session.beginBlock(); restored >= 0) {
        gainGeneration.store(0);
        gain.store(restored);
        gainGeneration.store(session.audioGeneration());
    }
    const auto generation = session.audioGeneration();
    sysexPorts.audioGeneration(generation);
    if (audioGeneration != generation) {
        audioGeneration = generation;
        waitingForSpace = false;
        settling.store(false);
        quietFrames = 0;
        if (generation && idleEnabled.load()) {
            cleanupGeneration.store(generation, std::memory_order_release);
            idleWake.notify();
        }
        sysexRemaining = 0;
        auditionRemaining = -1;
        midiRecovery = MidiRecovery::none;
    }
    if (generation) advanceMidiRecovery();
}

void Processor::processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi) {
    processAudioBlock(audio, midi, nullptr);
}

void Processor::processTimedBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi,
                                  std::int64_t& lockWaitNanoseconds) {
    lockWaitNanoseconds = 0;
    processAudioBlock(audio, midi, &lockWaitNanoseconds);
}

void Processor::processAudioBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi,
                                  std::int64_t* lockWait) {
    if (!hostRateSupported.load(std::memory_order_acquire)) {
        audio.clear();
        midi.clear();
        return;
    }
    // Signal before taking the lock. The end-of-block timestamp keeps the
    // idle worker parked once this callback relinquishes ownership.
    hostWaiting.store(true, std::memory_order_release);
    const auto waitStarted = Clock::now();
    std::lock_guard<std::mutex> lock(firmwareMutex);
    const auto waited = std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - waitStarted).count();
    if (lockWait) *lockWait = waited;
    // Only the host callback writes the peak, under firmwareMutex.
    if (!isNonRealtime() && waited / 1000 > maximumWaitUs.load(std::memory_order_relaxed))
        maximumWaitUs.store(waited / 1000, std::memory_order_relaxed);
    hostWaiting.store(false, std::memory_order_release);
    if (audio.getNumSamples() > 0) idleSliceFrames = idleSliceSize(audio.getNumSamples());
    juce::ScopedNoDenormals noDenormals;
    const bool ready = beginFirmwareBlock();
    if (audio.getNumChannels() < 2 || !ready) {
        audio.clear();
        midi.clear();
        lastHostBlock.store(clockMs(), std::memory_order_release);
        return;
    }

    // Rendering overwrites the enabled buses, including its silent fallback.
    for (int channel = getTotalNumOutputChannels(); channel < audio.getNumChannels(); ++channel)
        audio.clear(channel, 0, audio.getNumSamples());
    RenderBlock block{audio.getWritePointer(0), audio.getWritePointer(1)};
    for (int bus = 1; bus < 3; ++bus) {
        if (!getBus(false, bus)->isEnabled()) continue;
        auto channels = getBusBuffer(audio, false, bus);
        for (int side = 0; side < 2; ++side)
            block.direct[2 * (bus - 1) + side] = channels.getWritePointer(side);
    }

    deliverHostMidi(block, audio.getNumSamples(), midi);
    renderUntil(block, audio.getNumSamples());
    midi.clear();
    finishFirmwareBlock(block, audio.getNumSamples());
    if (session.fault.load()) audio.clear();
    const auto finished = Clock::now();
    if (!isNonRealtime() && audio.getNumSamples() > 0 &&
        std::chrono::duration<double>(finished - waitStarted).count() * hostRate > audio.getNumSamples())
        lateBlocks.fetch_add(1, std::memory_order_relaxed);
    lastHostBlock.store(std::chrono::duration_cast<std::chrono::milliseconds>(
                            finished.time_since_epoch()).count(), std::memory_order_release);
}

bool Processor::beginFirmwareBlock() noexcept {
    // Read before adoption so provisional startup defaults stay silent.
    const bool waitingForRestore = restoringOverDefaults.load() && session.busy.load();
    beginAudioBlock();
    if (waitingForRestore && audioGeneration == startupDefaultGeneration) return false;
    if (audition.exchange(false) && audioGeneration && midiRecovery == MidiRecovery::none) {
        const std::uint8_t retrigger[]{0x80, 60, 0, 0x90, 60, 100};
        const bool held = auditionRemaining >= 0;
        if (session.midi(retrigger + (held ? 0 : 3), held ? 6 : 3))
            auditionRemaining = int(hostRate * .5);
        else
            recoverMidiOverload();
    }

    return true;
}

void Processor::deliverHostMidi(RenderBlock& block, int samples, const juce::MidiBuffer& midi) noexcept {
    unsigned events = 0, mirrored = 0;
    constexpr unsigned mirrorBudget = 4096;
    for (const auto event : midi) {
        if (!audioGeneration || midiRecovery != MidiRecovery::none) break;
        // Logic can mirror the direct IAC stream as duplicate or incomplete AU events.
        // Exclude those before accounting, rendering, validation or queueing.
        if (wrapperType == wrapperType_AudioUnit && event.numBytes > 0 &&
            (event.data[0] == 0xf0 || event.data[0] == 0xf7) && sysexPorts.directInputSelected()) {
            if (++mirrored > mirrorBudget) {
                // The unscreened tail may include releases. Drain the UART before
                // releasing held notes. Never pass a mirrored packet to SysEx.
                mirrorLimitHits.fetch_add(1, std::memory_order_relaxed);
                recoverMidiOverload();
                break;
            }
            continue;
        }
        if (events++ == hostEventLimit) {
            recoverMidiOverload();
            break;
        }
        renderUntil(block, juce::jlimit(block.offset, samples, event.samplePosition));
        if (midiRecovery != MidiRecovery::none) break;
        if (event.numBytes > 0 && event.data[0] == 0xf0)
            sysexPorts.hostInput(event.data, unsigned(event.numBytes));
        else if (validShortMessage(event.data, event.numBytes) &&
                 !session.midi(event.data, std::size_t(event.numBytes)))
            recoverMidiOverload();
    }
}

void Processor::deliverDueSysex() noexcept {
    if (sysexRemaining > 0 || midiRecovery != MidiRecovery::none) return;

    // Leave the complete packet queued until even the largest frame fits.
    // The firmware owner is the only UART producer during this slice.
    const bool pending = sysexPorts.hasPendingInput();
    const bool blocked = pending && session.midiInputSpace() < Sysex7Assembler::maxFrameSize;
    if (blocked && !waitingForSpace) sysexDeferrals.fetch_add(1, std::memory_order_relaxed);
    waitingForSpace = blocked;
    if (!pending || blocked) return;
    NativeSysexPorts::Packet packet;
    // Close the gate before removing the final queued packet.
    const bool alreadySettling = settling.exchange(true);
    if (!sysexPorts.popInput(packet)) {
        if (!alreadySettling) settling.store(false);
        return;
    }
    quietFrames = 0;
    const bool accepted = session.midi(packet.bytes.data(), packet.size);
    sysexPorts.finishInput(packet, accepted);
    if (!accepted) recoverMidiOverload();

    const auto microseconds =
        u220::sysex::transmissionUs(packet.bytes.data(), packet.size, sysexPorts.safePacing());
    sysexRemaining = std::max(1, int(std::ceil(microseconds * hostRate / 1000000.)));
}

void Processor::renderUntil(RenderBlock& block, int end) noexcept {
    while (block.offset < end) {
        deliverDueSysex();

        int count = end - block.offset;
        if (sysexRemaining > 0) count = std::min(count, sysexRemaining);
        if (auditionRemaining >= 0) count = std::min(count, auditionRemaining);
        if (count > 0) {
            if (block.left) {
                auto channels = block.direct;
                for (auto*& channel : channels)
                    if (channel) channel += block.offset;
                session.render(block.left + block.offset, block.right + block.offset, std::size_t(count),
                               hostRate, channels);
            } else {
                session.advanceWithoutOutput(std::size_t(count), hostRate);
            }
            block.offset += count;
            if (sysexRemaining > 0) sysexRemaining -= count;
            if (auditionRemaining >= 0) auditionRemaining -= count;
        }
        if (auditionRemaining == 0) stopAudition();
    }
}

void Processor::updateTransferGate(int samples) noexcept {
    if (!settling.load(std::memory_order_relaxed)) return;
    // Firmware housekeeping changes RAM even at rest. Wait for the UART
    // and pacing, then require a current publication after the settling window.
    constexpr double settleSeconds = .120;
    if (sysexRemaining > 0 || !session.midiInputEmpty() || midiRecovery != MidiRecovery::none) {
        quietFrames = 0;
        return;
    }
    if (quietFrames == 0) {
        // Start at the next block boundary. This block may contain the final byte.
        quietFrames = int(std::ceil(hostRate * settleSeconds));
        return;
    }
    quietFrames = std::max(1, quietFrames - samples);
    if (quietFrames == 1 && session.soundPublished())
        settling.store(false, std::memory_order_release);
}

void Processor::finishFirmwareBlock(RenderBlock& block, int samples, bool publish) noexcept {
    if (session.takeMidiOutOverflow()) sysexPorts.outputOverflow();
    std::array<std::uint8_t, u220::midiTransmitCapacity> outgoing;
    std::size_t count = 0;
    while (count < outgoing.size() && session.takeMidiOut(outgoing[count]))
        ++count;
    if (count) sysexPorts.outputBytes(outgoing.data(), count, audioGeneration);

    auto* left = block.left;
    auto* right = block.right;
    const auto target = std::clamp(gain.load(), 0.f, 1.f);
    const auto smoothing = float(std::min(1., 1. / (hostRate * .005)));
    // Once float rounding stalls the ramp, settle at the requested gain.
    if (gainNow + (target - gainNow) * smoothing == gainNow) {
        gainNow = target;
        if (left && target != 1.f) {
            juce::FloatVectorOperations::multiply(left, target, samples);
            juce::FloatVectorOperations::multiply(right, target, samples);
        }
    } else {
        for (int i = 0; i < samples; ++i) {
            gainNow += (target - gainNow) * smoothing;
            if (left) {
                left[i] *= gainNow;
                right[i] *= gainNow;
            }
        }
    }
    // An idle slice needs a fresh snapshot only when the quiet window expires.
    const bool completing = quietFrames > 0 && quietFrames <= samples + 1 &&
                            settling.load(std::memory_order_relaxed);
    if (publish || completing) session.publish(target);
    updateTransferGate(samples);
    const bool tail = audioGeneration && !session.fault.load() &&
                      (settling.load(std::memory_order_relaxed) || auditionRemaining >= 0 || sysexRemaining > 0 || !session.midiInputEmpty() ||
                       midiRecovery != MidiRecovery::none);
    if (tail && !pendingFirmwareTail.exchange(tail, std::memory_order_relaxed)) idleWake.notify();
    if (!tail) pendingFirmwareTail.store(false, std::memory_order_relaxed);
}

void Processor::stopAudition() noexcept {
    const std::uint8_t noteOff[]{0x80, 60, 0};
    if (!session.midi(noteOff, sizeof noteOff)) recoverMidiOverload();
    auditionRemaining = -1;
}

void Processor::recoverMidiOverload() noexcept {
    if (!audioGeneration || session.fault.load() || midiRecovery != MidiRecovery::none) return;
    midiRecovery = MidiRecovery::waitForQueue;
    auditionRemaining = -1;
    midiRecoveries.fetch_add(1, std::memory_order_relaxed);
}

void Processor::advanceMidiRecovery() noexcept {
    if (midiRecovery == MidiRecovery::none || !session.midiInputEmpty()) return;
    if (midiRecovery == MidiRecovery::releasing) {
        midiRecovery = MidiRecovery::none;
        return;
    }

    // Drain accepted messages first so recovery cannot interrupt a UART frame.
    // Release hold pedals before All Notes Off, including on the rhythm channel.
    std::array<std::uint8_t, 16 * 6> release{};
    for (unsigned channel = 0; channel < 16; ++channel) {
        const auto status = std::uint8_t(0xb0 | channel);
        release[channel * 6] = status;
        release[channel * 6 + 1] = 64;
        release[channel * 6 + 3] = status;
        release[channel * 6 + 4] = 123;
    }
    if (session.midi(release.data(), release.size())) midiRecovery = MidiRecovery::releasing;
}
