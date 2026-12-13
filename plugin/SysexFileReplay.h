#pragma once

#include "NativeSysexPorts.h"
#include "SysexFrame.h"
#include <algorithm>
#include <cstring>

namespace u220::sysex {
inline constexpr int transferLimit = 128 * 1024;

struct ReplayRequest {
    juce::File file;
    std::uint64_t generation;
    std::uint64_t epoch;
};

class FileReplay {
public:
    std::uint64_t packets = 0;

    const char* load(const ReplayRequest& request) {
        bytes.reset();
        offset = 0;
        packets = 0;
        juce::FileInputStream stream(request.file);
        if (!stream.openedOk()) return "Could not open the selected SysEx file.";
        return loadStream(stream, request);
    }

    template <class Stream> const char* loadStream(Stream& stream, const ReplayRequest& request) {
        cancel();
        offset = packets = 0;
        const auto length = stream.getTotalLength();
        if (length <= 0 || length > transferLimit) return "Could not read a SysEx file up to 128 KiB.";

        bytes.setSize(static_cast<std::size_t>(length));
        int total = 0;
        while (total < length) {
            const auto n = stream.read(static_cast<char*>(bytes.getData()) + total, int(length) - total);
            if (n <= 0) break;
            total += n;
        }
        char extra;
        const auto trailing = stream.read(&extra, 1);
        if (stream.getStatus().failed() || total != length || trailing != 0) {
            cancel();
            return "SysEx file changed or could not be read completely. Select the file again.";
        }

        const auto* data = static_cast<const std::uint8_t*>(bytes.getData());
        for (std::size_t start = 0; start < bytes.getSize();) {
            const auto* frame = data + start;
            const auto* limit = frame + std::min(bytes.getSize() - start, Sysex7Assembler::maxFrameSize);
            const auto* end = std::find(frame, limit, std::uint8_t(0xf7));
            if (end == limit || !validFrame(frame, std::size_t(end - frame + 1))) {
                cancel();
                return "SysEx file needs complete frames up to 266 bytes.";
            }
            start = std::size_t(end - data + 1);
        }

        generation = request.generation;
        epoch = request.epoch;
        return "Feeding SysEx file to the native MIDI input.";
    }

    bool active() const noexcept { return offset < bytes.getSize(); }

    void cancel() { bytes.reset(); }

    template <class TryPush> void feed(TryPush&& tryPush) {
        while (active()) {
            const auto* data = static_cast<const std::uint8_t*>(bytes.getData());
            const auto* end = std::find(data + offset, data + bytes.getSize(), std::uint8_t(0xf7));
            NativeSysexPorts::Packet packet;
            packet.size = unsigned(end - (data + offset) + 1);
            packet.generation = generation;
            packet.epoch = epoch;
            packet.file = true;
            packet.last = end + 1 == data + bytes.getSize();
            std::memcpy(packet.bytes.data(), data + offset, packet.size);
            if (!tryPush(packet)) return;
            offset += packet.size;
            ++packets;
        }
        cancel();
    }

    bool matches(std::uint64_t currentGeneration, std::uint64_t currentEpoch) const noexcept {
        return generation == currentGeneration && epoch == currentEpoch;
    }

private:
    juce::MemoryBlock bytes;
    std::size_t offset = 0;
    std::uint64_t generation = 0, epoch = 0;
};
} // namespace u220::sysex
