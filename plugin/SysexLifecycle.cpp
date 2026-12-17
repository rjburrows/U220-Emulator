#include "NativeSysexImpl.h"

using namespace u220::ports;

bool NativeSysexPorts::Impl::takeControls(Controls& controls) {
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

void NativeSysexPorts::Impl::stopInput(Ports& ports) {
    accepting.store(false, std::memory_order_release);
    if (ports.input) ports.input->stop();
    ports.input.reset();
    if (direct) direct->incoming.clearStopped();
}

void NativeSysexPorts::Impl::openInput(Ports& ports) {
    if (ports.inputId.isNotEmpty()) {
        if (!direct) {
            direct = std::make_unique<DirectQueues>();
            publishedDirect.store(direct.get(), std::memory_order_release);
        }
        ports.input = backend->openInput(ports.inputId, *this);
        if (!ports.input) inputFault.store(PortFault::open);
    }
}

void NativeSysexPorts::Impl::applyPortControls(const Controls& controls, Ports& ports, OutputFrame& frame,
                                               std::string& message) {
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

void NativeSysexPorts::Impl::checkDevices(Ports& ports) {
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
