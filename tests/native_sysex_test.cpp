#include "../plugin/NativeSysexPorts.h"
#include "../plugin/Processor.h"
#include "../src/engine.h"
#include "../plugin/SysexFileReplay.h"
#include "../plugin/SysexOutputFrame.h"
#include "../plugin/SysexQueues.h"
#include "../plugin/SysexTransfer.h"
#include <chrono>
#include <cstring>
#include <iostream>
#include <future>
#include <stdexcept>
#include <thread>

namespace {
using Bytes = std::vector<std::uint8_t>;
const Bytes request{0xf0, 0x41, 0x10, 0x2b, 0x11, 0, 0, 0, 0, 0, 0x10, 0x70, 0xf7};

void check(bool passed, const char* message) {
    if (!passed) throw std::runtime_error(message);
}

template <class Predicate> void waitFor(Predicate ready, const char* message) {
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(3);
    while (!ready()) {
        check(std::chrono::steady_clock::now() < until, message);
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
}

void checkFileReplay() {
    juce::TemporaryFile file(".syx");
    Bytes data{0xf0, 1, 0xf7, 0xf0, 2, 0xf7};
    check(file.getFile().replaceWithData(data.data(), data.size()), "write two test frames");
    u220::sysex::FileReplay replay;
    replay.load({file.getFile(), 7, 3});
    replay.feed([&](const auto& packet) {
        if (replay.packets == 1) return false;
        check(packet.size == 3 && packet.bytes[1] == 1, "first replay frame");
        return true;
    });
    check(replay.active() && replay.packets == 1, "full queue leaves second frame pending");
    replay.feed([](const auto& packet) {
        check(packet.size == 3 && packet.bytes[1] == 2 && packet.generation == 7 && packet.epoch == 3,
              "resume with exact pending frame and destination");
        return true;
    });
    check(!replay.active() && replay.packets == 2, "both frames delivered once");
    data.pop_back();
    check(file.getFile().replaceWithData(data.data(), data.size()), "write truncated fixture");
    replay.load({file.getFile(), 7, 3});
    check(!replay.active() && replay.packets == 0, "reject entire file with truncated final frame");
}

void checkCompleteFrameParity() {
    juce::TemporaryFile file(".syx");
    const std::pair<Bytes, bool> cases[]{
        {{0xf0, 0x01, 0x7f, 0xf7}, true}, {{0xf0, 0xf7}, true},  {{0xf0, 0x80, 0xf7}, false},
        {{0xf0, 0xf8, 0xf7}, false},      {{0xf0, 0x01}, false}, {{0x41, 0xf7}, false},
    };
    for (const auto& [data, accepted] : cases) {
        check(file.getFile().replaceWithData(data.data(), data.size()), "write frame parity fixture");
        u220::sysex::FileReplay replay;
        replay.load({file.getFile(), 1, 1});
        check(replay.active() == accepted, "file framing decision");

        NativeSysexPorts ports;
        ports.audioGeneration(1);
        check(ports.hostInput(data.data(), unsigned(data.size())) == accepted,
              "host framing decision matches file replay");
    }
}

void checkOutputFrame() {
    u220::sysex::OutputFrame frame;
    using Result = u220::sysex::OutputFrame::Result;
    frame.append({1, 1, 0xf0});
    frame.append({1, 1, 0xf8});
    check(frame.size == 1, "real-time byte is excluded from SysEx");
    check(frame.append({1, 2, 0xf7}) == Result::partial && frame.size == 0,
          "destination change discards partial frame");
    frame.append({1, 2, 0xf0});
    for (size_t i = 1; i + 1 < frame.bytes.size(); ++i)
        frame.append({1, 2, 0});
    check(frame.append({1, 2, 0xf7}) == Result::complete, "maximum length frame completes");
    frame.append({1, 2, 0xf0});
    for (size_t i = 1; i < frame.bytes.size(); ++i)
        frame.append({1, 2, 0});
    check(frame.append({1, 2, 0xf7}) == Result::overflow && frame.size == 0, "oversized frame is discarded");
}

void checkBoundedAssembly() {
    using Result = Sysex7Assembler::Result;
    Sysex7Assembler assembler;
    check(assembler.push(0, 3, 0x30034110, 0x2b000000) == Result::complete, "decode a complete SysEx7 packet");
    const Bytes expected{0xf0, 0x41, 0x10, 0x2b, 0xf7};
    check(assembler.size() == expected.size() &&
              std::equal(expected.begin(), expected.end(), assembler.bytes()),
          "reconstruct exact MIDI SysEx");

    check(assembler.push(1, 6, 0, 0) == Result::pending, "begin a fragmented frame");
    for (unsigned i = 0; i < 42; ++i)
        check(assembler.push(2, 6, 0, 0) == Result::pending, "assemble bounded continuation");
    check(assembler.push(3, 6, 0, 0) == Result::complete && assembler.size() == Sysex7Assembler::maxFrameSize,
          "accept a frame exactly at the limit");

    check(assembler.push(1, 6, 0, 0) == Result::pending, "begin second fragmented frame");
    for (unsigned i = 0; i < 43; ++i)
        check(assembler.push(2, 6, 0, 0) == Result::pending, "hold at the payload limit");
    check(assembler.push(3, 1, 0, 0) == Result::invalid, "reject above the limit before appending a byte");
    check(assembler.push(3, 0, 0, 0) == Result::invalid, "reject an unmatched terminator");
    check(assembler.push(0, 7, 0, 0) == Result::invalid, "reject invalid packet length");
    check(assembler.push(0, 1, 0x00008000, 0) == Result::invalid, "reject a non-data payload byte");
    check(assembler.push(0, 0, 0, 0) == Result::complete && assembler.size() == 2,
          "resume with the next complete frame");
}

struct Backend final : MidiTransferBackend {
    struct Input final : MidiInputConnection {
        bool start() override { return true; }
        void stop() override {}
    };
    struct Output final : MidiOutputConnection {
        explicit Output(Backend& owner) : backend(owner) {}
        bool send(const juce::MidiMessage& message) override {
            if (backend.throwSend.load()) throw std::runtime_error("backend failed");
            if (backend.failSend.load()) return false;
            backend.sending.store(true);
            if (backend.holdSend.valid()) backend.holdSend.wait();
            const std::lock_guard<std::mutex> lock(backend.mutex);
            backend.sent.emplace_back(message.getRawData(), message.getRawData() + message.getRawDataSize());
            return true;
        }
        Backend& backend;
    };

    bool available(const juce::String&, bool input) override { return !input || inputConnected.load(); }
    std::unique_ptr<MidiInputConnection> openInput(const juce::String&, MidiSysexReceiver& receiver) override {
        callback.store(&receiver);
        return std::make_unique<Input>();
    }
    std::unique_ptr<MidiOutputConnection> openOutput(const juce::String&) override {
        return std::make_unique<Output>(*this);
    }
    void receive(const Bytes& bytes) { callback.load()->receiveSysex(bytes.data(), bytes.size()); }
    std::vector<Bytes> output() const {
        const std::lock_guard<std::mutex> lock(mutex);
        return sent;
    }
    std::atomic<MidiSysexReceiver*> callback{nullptr};
    std::shared_future<void> holdSend;
    std::atomic<bool> throwSend{false}, failSend{false};
    std::atomic<bool> sending{false}, inputConnected{true};
    mutable std::mutex mutex;
    std::vector<Bytes> sent;
};

void expectInput(NativeSysexPorts& ports, std::uint64_t generation) {
    NativeSysexPorts::Packet packet;
    waitFor([&] { return ports.popInput(packet); }, "receive a complete live SysEx frame");
    check(packet.generation == generation && packet.size == request.size() &&
              std::memcmp(packet.bytes.data(), request.data(), request.size()) == 0,
          "exact input frame");
    ports.finishInput(packet, true);
}
} // namespace

void runNativeSysexTest(const char* romFolder, const char* factoryCapture) {
    checkFileReplay();
    checkCompleteFrameParity();
    checkOutputFrame();
    checkBoundedAssembly();
    {
        u220::sysex::FileTransfer file;
        const auto first = file.prepare();
        file.active.store(first);
        const auto second = file.prepare();
        file.active.store(second);
        check(!file.finish(first, true, true) && std::uint32_t(file.progress.load()) == 0,
              "stale completion cannot advance a newer transfer");
        check(file.finish(second, true, true) && file.finished.load() == second, "complete the current file");
        u220::sysex::PacketQueue<1> queue;
        NativeSysexPorts::Packet source, target;
        source.size = 1;
        source.bytes[0] = 7;
        source.epoch = 10;
        source.last = true;
        check(queue.push(source) && !queue.push(source) && queue.pop(target) && target.last &&
                  target.epoch == 10 && target.bytes[0] == 7 && queue.empty(),
              "bounded packet metadata and payload");
    }
    for (unsigned size = 2; size <= Sysex7Assembler::maxFrameSize; ++size) {
        Bytes bytes(size, 0x41);
        bytes.front() = 0xf0;
        bytes.back() = 0xf7;
        Sysex7Assembler assembly;
        auto status = Sysex7Assembler::Result::pending;
        check(u220::sysex::encodePackets(bytes.data(), bytes.size(), 15,
                                         [&](auto words) {
                                             check((words[0] >> 24) == 0x3f, "preserve group 16");
                                             status = assembly.push((words[0] >> 20) & 15,
                                                                    (words[0] >> 16) & 15, words[0], words[1]);
                                             return status != Sysex7Assembler::Result::invalid;
                                         }),
              "pack SysEx7");
        check(status == Sysex7Assembler::Result::complete && assembly.size() == bytes.size() &&
                  std::equal(bytes.begin(), bytes.end(), assembly.bytes()),
              "round trip all packet sizes");
    }
    {
        struct Stream {
            int length, offset = 0;
            int getTotalLength() const { return length; }
            juce::Result getStatus() const { return juce::Result::ok(); }
            int read(void* target, int) {
                if (offset == int(request.size())) return 0;
                *static_cast<unsigned char*>(target) = request[offset++];
                return 1;
            }
        };
        for (int delta : {-1, 0, 1}) {
            Stream stream{int(request.size()) + delta};
            u220::sysex::FileReplay replay;
            replay.loadStream(stream, {{}, 1, 1});
            check(replay.active() == (delta == 0), "handle short reads, growth and shrinkage");
        }
    }
    {
        auto failing = std::make_shared<Backend>();
        NativeSysexPorts test(failing);
        test.audioGeneration(1);
        for (int mode : {1, 2, 0}) {
            failing->failSend = mode == 1;
            failing->throwSend = mode == 2;
            test.configure({}, "out");
            waitFor([&] { return test.view().outputOpen; }, "reopen backend");
            test.outputBytes(request.data(), request.size(), 1);
            if (mode) {
                waitFor(
                    [&] {
                        auto view = test.view();
                        return view.outputError && !view.outputOpen &&
                               view.message.find(mode == 1 ? "submission failed" : "worker failed") !=
                                   std::string::npos;
                    },
                    "report driver rejection and worker exceptions");
                check(test.view().sent == 0, "failed submissions are not counted");
            } else
                waitFor([&] { return test.view().sent == 1; }, "recover after backend exception");
        }
    }
    auto backend = std::make_shared<Backend>();
    NativeSysexPorts ports(backend);
    ports.audioGeneration(1);
    check(!ports.directInputSelected(), "host input available by default");
    ports.configure("software-in", "software-out");
    check(ports.directInputSelected(), "direct selection visible before worker opens port");
    waitFor(
        [&] {
            const auto v = ports.view();
            return v.inputOpen && v.outputOpen;
        },
        "open software ports");
    backend->receive(request);
    expectInput(ports, 1);
    check(ports.hostInput(request.data(), unsigned(request.size())), "accept host SysEx");
    expectInput(ports, 1);
    check(ports.hostInput(request.data(), unsigned(request.size())), "queue old generation");
    waitFor([&] { return ports.view().received == 3; }, "Diagnostics counts host and direct frames");
    ports.audioGeneration(2);
    NativeSysexPorts::Packet discarded;
    check(!ports.popInput(discarded), "discard stale input after engine replacement");

    Bytes reply{0xf0, 0x41, 0x10, 0x2b, 0x12, 0, 0, 0, 0, 0, 0xf7}; // Synthetic framing test.
    if (romFolder) {
        for (unsigned rev = 0; rev < 3; ++rev) {
            u220::Engine engine(u220::prepareRoms(romFolder, rev));
            check(engine.initializeBlank(), "boot ROM for live SysEx");
            std::uint8_t byte;
            while (engine.takeMidiOut(byte)) {
            }
            check(engine.midi(request.data(), request.size()) && engine.runMilliseconds(1200),
                  "receive native RQ1");
            reply.clear();
            while (engine.takeMidiOut(byte))
                if (byte < 0xf8) reply.push_back(byte);
            check(reply.size() == 26 && reply[0] == 0xf0 && reply[4] == 0x12 && reply.back() == 0xf7,
                  "native firmware emits the setup DT1 reply");
            unsigned checksum = 0;
            for (std::size_t i = 5; i + 1 < reply.size(); ++i)
                checksum += reply[i];
            check(checksum % 128 == 0, "native reply checksum");
        }
    }
    std::promise<void> releaseSend;
    backend->holdSend = releaseSend.get_future().share();
    for (const auto byte : reply)
        ports.outputByte(byte, 2);
    waitFor([&] { return backend->sending.load(); }, "MIDI driver entered send");
    auto diagnostics = std::async(std::launch::async, [&] { return ports.view(); });
    const bool responsive = diagnostics.wait_for(std::chrono::seconds(1)) == std::future_status::ready;
    auto change = std::async(std::launch::async, [&] { ports.configure("software-in", "replacement-out"); });
    const bool queued = change.wait_for(std::chrono::seconds(1)) == std::future_status::ready;
    const bool switching = queued && ports.view().message == "Switching MIDI ports...";
    releaseSend.set_value();
    check(queued && switching, "port configuration acknowledges immediately during a stalled send");
    waitFor(
        [&] {
            const auto v = ports.view();
            return v.outputOpen && v.output == "replacement-out";
        },
        "worker applies new port after the in-flight send returns");
    check(responsive, "Diagnostics remains responsive during a stalled MIDI send");
    waitFor([&] { return backend->output().size() == 1; }, "send captured native output");
    check(backend->output().front() == reply && ports.capture() == reply, "exact transmit and capture");

    backend->callback.load()->rejectSysex();
    waitFor(
        [&] {
            const auto v = ports.view();
            return v.inputError && v.message.find("Malformed") != std::string::npos;
        },
        "report malformed direct input with the recovery reason");
    backend->receive(request);
    check(!ports.popInput(discarded), "reject direct packets while input is stopped");
    const auto faultTicket = ports.interruption();
    check(faultTicket != 0, "direct input fault protects resume");
    ports.resetInput();
    check(ports.interruption() != 0, "reset is not confirmation");
    waitFor(
        [&] {
            const auto v = ports.view();
            return v.inputOpen && !v.inputError;
        },
        "reset after malformed input");
    backend->receive(request);
    expectInput(ports, 2);

    backend->inputConnected.store(false);
    waitFor(
        [&] {
            const auto v = ports.view();
            return v.inputError && v.message.find("MIDI input disconnected") != std::string::npos;
        },
        "preserve the disconnected input reason");
    backend->inputConnected.store(true);
    ports.clearCapture();
    ports.configure({}, {});
    waitFor([&] { return !ports.view().inputOpen && !ports.view().outputOpen; }, "close direct ports");
    for (const auto byte : reply)
        ports.outputByte(byte, 2);
    waitFor([&] { return ports.capture() == reply; }, "capture without an output port");
    check(backend->output().size() == 1, "None sends no MIDI");
    juce::TemporaryFile file(".syx");
    check(file.getFile().replaceWithData(request.data(), request.size()), "write synthetic SysEx fixture");
    ports.importFile(file.getFile());
    expectInput(ports, 2);
    waitFor(
        [&] {
            const auto v = ports.view();
            return v.received == 5 && v.filePackets == 1 && v.fileDelivered == 1 && !v.fileActive;
        },
        "Diagnostics counts replayed frames and reports the latest file");

    Bytes longReplay;
    constexpr unsigned longReplayPackets = 490;
    Bytes fullFrame(Sysex7Assembler::maxFrameSize, 0x01);
    fullFrame.front() = 0xf0;
    fullFrame.back() = 0xf7;
    for (unsigned i = 0; i < longReplayPackets; ++i)
        longReplay.insert(longReplay.end(), fullFrame.begin(), fullFrame.end());
    check(file.getFile().replaceWithData(longReplay.data(), longReplay.size()),
          "write replay larger than the input queue");
    ports.importFile(file.getFile());
    waitFor(
        [&] {
            const auto v = ports.view();
            return v.filePackets > 0 && v.filePackets < longReplayPackets;
        },
        "file fills the bounded queue before the consumer resumes");
    const std::uint8_t malformed[]{0xf0, 0x80, 0xf7};
    check(!ports.hostInput(malformed, sizeof malformed), "host rejects an invalid frame during a file import");
    ports.importFile(file.getFile());
    check(ports.view().fileStatus.find("already in progress") != std::string::npos,
          "a second file is refused while the first owns delivery");
    for (unsigned i = 0; i < longReplayPackets; ++i) {
        NativeSysexPorts::Packet packet;
        waitFor([&] { return ports.popInput(packet); }, "receive next large replay frame");
        check(packet.file && packet.size == fullFrame.size() &&
                  std::equal(fullFrame.begin(), fullFrame.end(), packet.bytes.begin()),
              "large replay frame remains intact");
        ports.finishInput(packet, true);
    }
    waitFor(
        [&] {
            const auto v = ports.view();
            return v.received == 5 + longReplayPackets && v.filePackets == longReplayPackets &&
                   v.fileDelivered == longReplayPackets && !v.fileActive && v.inputError;
        },
        "consuming the queue wakes file replay and preserves the cumulative count");
    {
        Processor captureProcessor;
        auto& capturePorts = captureProcessor.sysexPorts;
        capturePorts.audioGeneration(7);
        constexpr unsigned chunkFrames = 40;
        unsigned capturedFrames = 0;
        while (capturedFrames < u220::sysex::transferLimit / fullFrame.size()) {
            const auto count =
                std::min(chunkFrames, unsigned(u220::sysex::transferLimit / fullFrame.size() - capturedFrames));
            for (unsigned i = 0; i < count; ++i)
                capturePorts.outputBytes(fullFrame.data(), fullFrame.size(), 7);
            capturedFrames += count;
            waitFor([&] { return capturePorts.view().captureBytes == capturedFrames * fullFrame.size(); },
                    "capture a bounded batch of complete frames");
        }
        capturePorts.outputBytes(fullFrame.data(), fullFrame.size(), 7);
        waitFor([&] { return capturePorts.view().captureIncomplete; },
                "overflow marks SysEx capture incomplete");
        capturePorts.outputBytes(request.data(), request.size(), 7);
        juce::TemporaryFile savedCapture(".syx");
        check(captureProcessor.exportSysex(savedCapture.getFile(), false).get().contains("incomplete") &&
                  !savedCapture.getFile().existsAsFile(),
              "incomplete capture requires opt-in");
        check(captureProcessor.exportSysex(savedCapture.getFile(), true).get().contains("Partial") &&
                  savedCapture.getFile().getSize() == juce::int64(capturedFrames * fullFrame.size()),
              "partial export contains only the contiguous captured prefix");
        capturePorts.clearCapture();
        check(!capturePorts.view().captureIncomplete && !capturePorts.view().captureBytes,
              "clear resets the partial capture state");
    }
    {
        NativeSysexPorts replayPorts;
        replayPorts.audioGeneration(9);
        replayPorts.importFile(file.getFile()); // The long replay leaves more frames queued.
        NativeSysexPorts::Packet oldPacket, newPacket;
        waitFor([&] { return replayPorts.popInput(oldPacket); }, "hold one replay packet in flight");
        replayPorts.resetInput();
        check(replayPorts.interruption() != 0, "cancelled file protects resume");
        juce::TemporaryFile replacement(".syx");
        check(replacement.getFile().replaceWithData(request.data(), request.size()),
              "write the replacement replay");
        replayPorts.importFile(replacement.getFile());
        waitFor([&] { return replayPorts.popInput(newPacket); }, "receive the replacement packet");
        check(newPacket.last && newPacket.epoch != oldPacket.epoch && newPacket.size == request.size() &&
                  std::equal(request.begin(), request.end(), newPacket.bytes.begin()),
              "cancelled replay cannot leak frames into the replacement");
        replayPorts.finishInput(oldPacket, true);
        check(replayPorts.view().fileActive && replayPorts.view().fileDelivered == 0,
              "late acknowledgement cannot update or complete the replacement");
        replayPorts.finishInput(newPacket, true);
        waitFor(
            [&] {
                const auto v = replayPorts.view();
                return v.fileDelivered == 1 && !v.fileActive;
            },
            "only the replacement acknowledgement completes the new replay");
    }
    {
        Processor captureProcessor;
        auto& capturePorts = captureProcessor.sysexPorts;
        capturePorts.audioGeneration(11);
        capturePorts.outputBytes(request.data(), request.size(), 11);
        waitFor([&] { return capturePorts.capture() == request; },
                "capture a prefix before the output FIFO overflows");
        // A single oversized producer batch cannot fit even when the queue is empty.
        const Bytes oversized(65536, 0x01);
        capturePorts.outputBytes(oversized.data(), oversized.size(), 11);
        waitFor(
            [&] {
                const auto v = capturePorts.view();
                return v.outputError && v.captureIncomplete;
            },
            "an output FIFO overflow marks the capture incomplete");
        check(capturePorts.capture() == request, "output FIFO overflow retains the complete captured prefix");
        juce::TemporaryFile savedCapture(".syx");
        check(captureProcessor.exportSysex(savedCapture.getFile(), false).get().contains("incomplete") &&
                  !savedCapture.getFile().existsAsFile(),
              "a FIFO-truncated capture cannot be exported as complete");
    }
    if (factoryCapture) {
        u220::Engine engine(u220::prepareRoms(romFolder));
        check(engine.initializeBlank(), "initialize blank memory for regular factory file replay");
        const juce::File factory(factoryCapture);
        const auto fileSize = factory.getSize();
        check(fileSize > 0, "read the factory capture");
        ports.importFile(factory);
        juce::int64 transferred = 0;
        while (transferred < fileSize) {
            NativeSysexPorts::Packet packet;
            waitFor([&] { return ports.popInput(packet); }, "receive the next factory frame");
            const auto milliseconds = (packet.size * 32 + 99) / 100 + 120;
            check(engine.midi(packet.bytes.data(), packet.size) && engine.runMilliseconds(milliseconds),
                  "firmware processes the factory DT1 with safe pacing");
            ports.finishInput(packet, true);
            transferred += packet.size;
        }
        const std::uint8_t patch49[]{0xcf, 48};
        check(transferred == fileSize && engine.runMilliseconds(1200) && engine.midi(patch49, sizeof patch49) &&
                  engine.runMilliseconds(1200) &&
                  engine.view().lcd.row(0).find("P-49: Endymion") != std::string::npos,
              "regular file replay loads factory P-49 Endymion into the active firmware");
        std::cout << "PASS: regular SysEx file replay loads factory P-49 Endymion\n";
    }
    std::cout << "PASS: bounded SysEx input/output, generation reset and firmware capture\n";
}

namespace {
using Wrapper = juce::AudioProcessor;
using Frames = std::vector<Bytes>;

Frames readRecordedTrack(const char* path) {
    juce::FileInputStream stream{juce::File(juce::String::fromUTF8(path))};
    juce::MidiFile file;
    check(stream.openedOk() && file.readFrom(stream), "read private MIDI fixture");
    Frames frames;
    for (int i = 0; i < file.getNumTracks(); ++i) {
        const auto& track = *file.getTrack(i);
        bool selected = false;
        for (auto* event : track)
            if (event->message.isTrackNameEvent())
                selected = event->message.getTextFromTextMetaEvent() == "Roland U-220-Bulk";
        if (!selected) continue;
        for (auto* event : track) {
            const auto& m = event->message;
            if (!m.isSysEx()) continue;
            const auto& frame = frames.emplace_back(m.getRawData(), m.getRawData() + m.getRawDataSize());
            check(frame.size() >= 11 && u220::sysex::validFrame(frame.data(), frame.size()) &&
                  frame[1] == 0x41 && frame[3] == 0x2b && frame[4] == 0x12, "U-220 DT1 framing");
            unsigned sum = 0;
            for (size_t j = 5; j + 1 < frame.size(); ++j) sum += frame[j];
            check(sum % 128 == 0, "recorded DT1 checksum");
        }
    }
    check(frames.size() == 10, "expected ten recorded U-220 frames");
    return frames;
}

void injectDirect(Backend& backend, const Bytes& frame) {
    Sysex7Assembler input;
    unsigned complete = 0;
    check(u220::sysex::encodePackets(frame.data(), frame.size(), 0, [&](auto words) {
        auto result = input.push((words[0] >> 20) & 15, (words[0] >> 16) & 15, words[0], words[1]);
        if (result == Sysex7Assembler::Result::complete) {
            check(input.size() == frame.size() && std::equal(frame.begin(), frame.end(), input.bytes()),
                  "lossless SysEx7 assembly");
            backend.receive(Bytes(input.bytes(), input.bytes() + input.size()));
            ++complete;
        }
        return result != Sysex7Assembler::Result::invalid;
    }) && complete == 1, "one direct frame per message");
}

Bytes readRequest(const Bytes& patch) {
    const auto length = patch.size() - 10;
    Bytes rq{0xf0, 0x41, patch[2], 0x2b, 0x11, patch[5], patch[6], patch[7], 0,
             std::uint8_t(length / 128), std::uint8_t(length % 128)};
    unsigned sum = 0;
    for (size_t j = 5; j < rq.size(); ++j) sum += rq[j];
    rq.push_back((128 - sum % 128) % 128);
    rq.push_back(0xf7);
    return rq;
}

// Independent UART-only reference. Some DT1 fields need not echo verbatim.
Frames firmwareReference(const char* folder, const Frames& frames) {
    u220::Engine engine(u220::prepareRoms(folder, 2));
    check(engine.initializeBlank(), "boot reference firmware");
    const auto send = [&](const Bytes& bytes) {
        check(engine.midi(bytes.data(), bytes.size()) && engine.runMilliseconds(300), "reference UART");
        Bytes result;
        std::uint8_t byte;
        while (engine.takeMidiOut(byte))
            if (byte < 0xf8) result.push_back(byte);
        return result;
    };
    auto initial = send(readRequest(frames.front()));
    for (const auto& frame : frames) send(frame);
    Frames replies;
    for (const auto& frame : frames) {
        auto reply = send(readRequest(frame));
        std::cout << "address " << int(frame[5]) << "/" << int(frame[6]) << "/" << int(frame[7])
                  << " bytes " << reply.size() << " exact " << (reply == frame) << std::endl;
        check(reply.size() == frame.size() && u220::sysex::validFrame(reply.data(), reply.size()) &&
              std::equal(frame.begin(), frame.begin() + 8, reply.begin()), "reference DT1 reply");
        if (replies.size() >= 2) check(reply == frame, "recorded timbre and parameter readback");
        replies.push_back(reply);
    }
    check(initial != replies.front() && replies.front().size() == frames.front().size() &&
          std::equal(frames.front().begin(), frames.front().begin() + 32, replies.front().begin()),
          "reference patch changed to recorded name");
    return replies;
}

void checkRoute(const char* folder, Wrapper::WrapperType wrapper, bool safe, const Frames& frames, const Frames& reference) {
    auto backend = std::make_shared<Backend>();
    Wrapper::setTypeOfNextNewPlugin(wrapper);
    Processor processor({}, backend);
    Wrapper::setTypeOfNextNewPlugin(Wrapper::wrapperType_Undefined);
    processor.prepareToPlay(48000, 256);
    processor.selectFirmware(folder, 2);
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(20);
    while (processor.session.busy && std::chrono::steady_clock::now() < deadline)
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    check(!processor.session.busy, "firmware boot");
    juce::AudioBuffer<float> audio(2, 256);
    juce::MidiBuffer midi;
    const auto render = [&](int blocks) {
        for (int i = 0; i < blocks; ++i) processor.processBlock(audio, midi);
        check(!processor.session.fault && processor.midiRecoveries.load() == processor.mirrorLimitHits.load(), "only deliberate mirror saturation triggers recovery");
    };
    render(1);
    auto& ports = processor.sysexPorts;
    ports.setSafePacing(safe);
    ports.configure("virtual-in", "virtual-out");
    waitFor([&] { return ports.view().inputOpen && ports.view().outputOpen; }, "open ports");
    const auto host = [&](const Bytes& bytes) { midi.addEvent(bytes.data(), int(bytes.size()), 0); };
    const bool au = wrapper == Wrapper::wrapperType_AudioUnit;
    for (const auto& frame : frames) {
        injectDirect(*backend, frame);
        if (au) {
            midi.addEvent(frame.data(), 4, 0);
            host(frame);
            host(frame);
        }
    }
    waitFor([&] { return ports.view().received == frames.size(); }, "all direct frames received");
    if (au) {
        for (int i = 0; i < 513; ++i) host(frames.front());
    } else {
        host(request);
    }
    check(processor.transferBusy(), "direct input closes snapshot gate");
    render(1);
    check(processor.transferBusy(), "UART submission is not firmware completion");
    render(449);
    check(!processor.transferBusy(), "direct transfer settles after firmware service");
    const auto expected = frames.size() + (au ? 0 : 1);
    check(ports.view().received == expected && ports.view().submitted == expected &&
          !ports.view().inputError, "direct and host routing counts");
    if (frames.size() == 1) {
        waitFor([&] { return backend->output().size() == expected; }, "native replies");
        check(ports.capture().size() == 26 * expected, "firmware capture contains exactly the replies");
    } else {
        for (size_t i = 0; i < frames.size(); ++i) {
            const auto count = backend->output().size();
            injectDirect(*backend, readRequest(frames[i]));
            waitFor([&] { return ports.hasPendingInput(); }, "readback queued");
            render(100);
            waitFor([&] { return backend->output().size() > count; }, "native reply");
            check(backend->output().back() == reference[i], "readback matches isolated UART");
        }
        std::cout << "PASS: AU simulated direct input, safe pacing " << safe << std::endl;
    }
    if (!au) return;
    if (frames.size() == 1) {
        juce::TemporaryFile file(".syx");
        check(file.getFile().replaceWithData(request.data(), request.size()), "write file request");
        ports.importFile(file.getFile());
        waitFor([&] { return ports.hasPendingInput(); }, "file queued with direct selected");
        render(1);
        check(processor.transferBusy(), "file submission protects the default");
        render(224);
        waitFor([&] { return ports.view().fileDelivered == 1 && backend->output().size() == 2; },
                "file request reaches firmware with direct selected");

        midi.addEvent(request.data(), 3, 0);
        midi.addEvent(juce::MidiMessage::programChange(16, 1), 0);
        render(250);
        PanelDisplay display;
        check(processor.session.display(display) && display.lcd.row(0).substr(0, 4) == "P-02",
              "host program change survives malformed SysEx");
        midi.addEvent(juce::MidiMessage::programChange(16, 0), 0);
        render(250);
        midi.addEvent(juce::MidiMessage::controllerEvent(1, 7, 100), 0);
        midi.addEvent(juce::MidiMessage::pitchWheel(1, 9000), 0);
        midi.addEvent(juce::MidiMessage::noteOn(1, 60, juce::uint8(100)), 1);
        float peak = 0;
        for (int i = 0; i < 100; ++i) {
            render(1);
            peak = std::max(peak, audio.getMagnitude(0, 256));
        }
        check(peak > 0.0001f, "host performance MIDI remains audible");
        midi.addEvent(juce::MidiMessage::noteOff(1, 60), 0);
        render(30);
    }
    if (au) {
        const auto prior = ports.view().submitted;
        injectDirect(*backend, request);
        waitFor([&] { return ports.hasPendingInput(); }, "direct request queued before mirror flood");
        for (unsigned i = 0; i < 4200; ++i) host(request);
        render(240);
        check(processor.mirrorLimitHits == 1 && !ports.view().inputError &&
              ports.view().submitted == prior + 1 && !processor.transferBusy(),
              "bounded AU mirror flood leaves direct transfer intact");
    }
    ports.configure({}, "virtual-out");
    check(!ports.directInputSelected(), "None clears direct selection immediately");
    waitFor([&] { return ports.view().outputOpen; }, "input deselected");
    auto previous = ports.view().submitted;
    host(request);
    render(225);
    check(ports.view().submitted == previous + 1, "None restores host SysEx");
    midi.addEvent(request.data(), 4, 0);
    render(1);
    waitFor([&] { return ports.view().inputError; }, "host-only malformed input diagnosed");
}
} // namespace

void testAuDirectInput(const char* folder, const char* path) {
    const auto frames = path ? readRecordedTrack(path) : Frames{request};
    const auto reference = path ? firmwareReference(folder, frames) : Frames{};
    for (bool safe : {true, false}) checkRoute(folder, Wrapper::wrapperType_AudioUnit, safe, frames, reference);
    if (!path)
        for (auto wrapper : {Wrapper::wrapperType_Standalone, Wrapper::wrapperType_VST3})
            checkRoute(folder, wrapper, true, frames, reference);
}
