#include "factory_dump.h"
#include "engine.h"
#include <algorithm>
#include <fstream>
#include <stdexcept>
#include <vector>

namespace u220 {
namespace {
struct Frame {
    std::size_t offset, size;
    unsigned address, bytes;
};

constexpr unsigned address(unsigned high, unsigned middle) {
    return (high << 14) | (middle << 7);
}

struct Range { unsigned start, size; };

// Complete DT1 coverage in the U-220 factory dump, including its setup and
// temporary areas. Packet boundaries can vary within each address range.
constexpr Range ranges[]{
    {address(0, 0), 16}, {address(0, 6), 160},
    {address(0, 16), 64}, {address(0, 17), 64}, {address(0, 18), 64},
    {address(0, 19), 64}, {address(0, 20), 64}, {address(0, 21), 64},
    {address(0, 32), 1568}, {address(2, 0), 8192}, {address(3, 0), 10240},
    {address(5, 0), 6272}, {address(7, 0), 4096}
};

std::vector<Frame> validate(const std::vector<std::uint8_t>& data) {
    std::vector<Frame> frames;
    for (std::size_t start = 0; start < data.size();) {
        auto end = start + 1;
        while (end < data.size() && data[end] < 0x80) ++end;
        const auto size = end - start + 1;
        if (end == data.size() || data[end] != 0xf7 || data[start] != 0xf0 ||
            size < 11 || size > 138 || data[start + 1] != 0x41 ||
            data[start + 2] != 0x10 || data[start + 3] != 0x2b ||
            data[start + 4] != 0x12)
            throw std::runtime_error("Expected U-220 factory DT1 messages for device 17");
        unsigned sum = 0;
        for (auto i = start + 5; i < end; ++i) sum += data[i];
        if (sum % 128 != 0) throw std::runtime_error("Factory SysEx checksum mismatch");
        frames.push_back({start, size, address(data[start + 5], data[start + 6]) +
                          data[start + 7], static_cast<unsigned>(size - 10)});
        start = end + 1;
    }

    auto ordered = frames;
    std::sort(ordered.begin(), ordered.end(),
              [](const Frame& a, const Frame& b) { return a.address < b.address; });
    auto next = ordered.begin();
    for (const auto& range : ranges) {
        auto position = range.start;
        const auto end = position + range.size;
        while (next != ordered.end() && next->address == position && position < end) {
            position += next->bytes;
            ++next;
        }
        if (position != end) throw std::runtime_error("Incomplete or overlapping factory bank");
    }
    if (next != ordered.end()) throw std::runtime_error("Unexpected factory SysEx address");
    return frames;
}
}

void receiveFactoryDump(Engine& engine, const std::filesystem::path& file) {
    constexpr std::size_t maxFileSize = 64 * 1024;
    std::ifstream input(file, std::ios::binary | std::ios::ate);
    const auto size = input.tellg();
    if (size <= 0 || size > maxFileSize) throw std::runtime_error("Invalid factory SysEx file size");
    std::vector<std::uint8_t> data(static_cast<std::size_t>(size));
    input.seekg(0);
    if (!input.read(reinterpret_cast<char*>(data.data()), size))
        throw std::runtime_error("Could not read factory SysEx file");

    const auto frames = validate(data);
    for (const auto& frame : frames) {
        // MIDI transmits 10 bits per byte at 31.25 kbit/s. Leave the tested
        // inter-message margin for firmware processing after each packet.
        const auto milliseconds = static_cast<unsigned>((frame.size * 32 + 99) / 100 + 40);
        if (!engine.midi(data.data() + frame.offset, frame.size) ||
            !engine.runMilliseconds(milliseconds))
            throw std::runtime_error("Factory MIDI receive failed: " + engine.view().fault);
    }
    if (!engine.runMilliseconds(1200))
        throw std::runtime_error("Factory MIDI receive failed: " + engine.view().fault);
}
}
