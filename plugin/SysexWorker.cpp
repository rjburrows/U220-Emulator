#include "NativeSysexImpl.h"

using namespace u220::ports;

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

void NativeSysexPorts::Impl::updateView(const Ports& ports, const std::string& message, std::uint64_t received,
                                        std::uint64_t sent, std::uint64_t filePackets) {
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

void NativeSysexPorts::Impl::waitForWork(const Ports& ports) {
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

void NativeSysexPorts::Impl::run() noexcept {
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
            ++interruptions;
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

void NativeSysexPorts::Impl::servicePorts(Ports& ports) {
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
