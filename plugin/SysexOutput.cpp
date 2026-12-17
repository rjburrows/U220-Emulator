#include "midi_limits.h"
#include "NativeSysexImpl.h"

using namespace u220::ports;

void NativeSysexPorts::Impl::failOutput(PortFault fault) noexcept {
    if (fault == PortFault::queueOverflow || fault == PortFault::outputFrame) captureIncomplete.store(true);
    outputReady.store(false);
    auto clear = PortFault::none;
    if (outputFault.compare_exchange_strong(clear, fault, std::memory_order_acq_rel)) wake.notify();
}

bool NativeSysexPorts::Impl::currentOutput(const OutputByte& byte) const noexcept {
    return byte.generation && byte.generation == generation.load(std::memory_order_acquire) &&
           byte.epoch == epoch.load(std::memory_order_acquire);
}

void NativeSysexPorts::Impl::captureAndSend(const OutputByte& byte, const OutputFrame& frame, Ports& ports,
                                            std::uint64_t& sent) {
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
        ports.nextSend = Clock::now() + std::chrono::microseconds(
                                            u220::sysex::transmissionUs(frame.bytes.data(), frame.size, true));
    }
}

void NativeSysexPorts::Impl::drainOutput(Ports& ports, OutputFrame& frame, std::uint64_t& sent) {
    OutputByte byte;
    // Only this worker advances nextSend. Recheck pacing after a complete
    // frame, while retaining epoch and fault checks on every queued byte.
    if (ports.output && outputReady.load() && Clock::now() < ports.nextSend) return;
    for (unsigned i = 0; i < u220::midiTransmitCapacity; ++i) {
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
            if (ports.output && outputReady.load()) return;
            break;
        }
    }
}
