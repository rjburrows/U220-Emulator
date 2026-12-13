#include "Processor.h"
#include "SysexFrame.h"
#include <algorithm>
#include <cmath>
namespace {
constexpr unsigned hostEventLimit = 512;
using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;
constexpr auto idleQuantum = 10ms;
constexpr auto idleTail = 1s;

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
    return hostFrames > 0 ? std::clamp(hostFrames / 4, 8, maxIdleSliceFrames) : maxIdleSliceFrames;
}

void Processor::prepareToPlay(double rate, int maximumBlockSize) {
    std::lock_guard<std::mutex> lock(firmwareMutex);
    const bool supported = u220::supportedSampleRate(rate);
    if (supported) {
        if (auditionRemaining > 0) auditionRemaining = int(std::ceil(auditionRemaining * rate / hostRate));
        if (sysexRemaining > 0) sysexRemaining = int(std::ceil(sysexRemaining * rate / hostRate));
        hostRate = rate;
        // Yield firmware ownership sooner when the DAW has a short audio deadline.
        idleSliceFrames = idleSliceSize(maximumBlockSize);
        const auto duration = std::int64_t(std::ceil(2000. * std::max(0, maximumBlockSize) / rate));
        idleThresholdMs.store(std::max<std::int64_t>(250, duration));
        lastHostBlock.store(clockMs());
    }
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
    hostWaiting.store(true, std::memory_order_release);
    lastHostBlock.store(clockMs(), std::memory_order_release);
    const auto waitStarted = lockWait ? Clock::now() : Clock::time_point{};
    std::lock_guard<std::mutex> lock(firmwareMutex);
    if (lockWait)
        *lockWait = std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - waitStarted).count();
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
    lastHostBlock.store(clockMs(), std::memory_order_release);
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
    unsigned events = 0;
    for (const auto event : midi) {
        if (!audioGeneration || midiRecovery != MidiRecovery::none) break;
        if (events++ == hostEventLimit) {
            recoverMidiOverload();
            break;
        }
        renderUntil(block, juce::jlimit(block.offset, samples, event.samplePosition));
        if (midiRecovery != MidiRecovery::none) break;
        if (event.numBytes > 0 && event.data[0] == 0xf0)
            sysexPorts.hostInput(event.data, unsigned(event.numBytes));
        else if (event.numBytes > 0 && event.numBytes <= 3 && event.data[0] != 0xf7 &&
                 !session.midi(event.data, std::size_t(event.numBytes)))
            recoverMidiOverload();
    }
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
        if (hasIdleWork()) serviceUntil = now + idleTail;
        nextSlice = now + idleQuantum;
        int remaining = 0;
        do {
            if (hostWaiting.load(std::memory_order_acquire)) break;
            std::unique_lock<std::mutex> lock(firmwareMutex, std::try_to_lock);
            if (!lock || hostWaiting.load(std::memory_order_acquire) ||
                clockMs() - lastHostBlock.load(std::memory_order_acquire) < threshold)
                break;
            if (!remaining) remaining = int(hostRate / 100.);
            const int count = std::min(remaining, idleSliceFrames);
            if (!beginFirmwareBlock()) break;
            if (!audioGeneration) break;
            juce::ScopedNoDenormals noDenormals;
            RenderBlock block;
            renderUntil(block, count);
            finishFirmwareBlock(block, count);
            if (sysexRemaining > 0 || auditionRemaining >= 0 || !session.midiInputEmpty())
                serviceUntil = now + idleTail;
            remaining -= count;
        } while (remaining > 0 && !stopIdle.load(std::memory_order_relaxed));
    }
}

void Processor::deliverDueSysex() noexcept {
    if (sysexRemaining > 0 || midiRecovery != MidiRecovery::none) return;

    if (!sysexPorts.hasPendingInput()) return;
    NativeSysexPorts::Packet packet;
    if (!sysexPorts.popInput(packet)) return;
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

void Processor::finishFirmwareBlock(RenderBlock& block, int samples) noexcept {
    if (session.takeMidiOutOverflow()) sysexPorts.outputOverflow();
    std::array<std::uint8_t, 4096> outgoing;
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
    session.publish(target);
    const bool tail = audioGeneration && !session.fault.load() &&
                      (auditionRemaining >= 0 || sysexRemaining > 0 || !session.midiInputEmpty() ||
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
