#pragma once

#include "Sysex7Assembler.h"
#include <algorithm>

namespace u220::sysex {
// Standard MIDI uses ten serial bits per byte at 31,250 bits/s.
inline constexpr unsigned midiByteUs = 320;
inline constexpr unsigned dt1PauseUs = 120000;
inline unsigned transmissionUs(const std::uint8_t* data, unsigned size, bool safe) noexcept {
    const bool dt1 = size > 5 && data[1] == 0x41 && data[4] == 0x12;
    return size * midiByteUs + (safe && dt1 ? dt1PauseUs : 0u);
}
inline bool validFrame(const std::uint8_t* bytes, std::size_t size) noexcept {
    return bytes && size >= 2 && size <= Sysex7Assembler::maxFrameSize && bytes[0] == 0xf0 &&
           bytes[size - 1] == 0xf7 &&
           std::all_of(bytes + 1, bytes + size - 1, [](std::uint8_t byte) { return byte < 0x80; });
}

// SysEx7 UMP omits F0 and F7 and carries up to six data bytes per packet.
template <class Emit>
bool encodePackets(const std::uint8_t* bytes, std::size_t size, unsigned group, Emit emit) {
    if (group > 15 || !validFrame(bytes, size)) return false;
    const auto payload = size - 2;
    std::size_t offset = 0;
    do {
        const auto count = std::min<std::size_t>(6, payload - offset);
        const unsigned status = payload <= 6 ? 0 : offset == 0 ? 1 : offset + count == payload ? 3 : 2;
        std::array<std::uint32_t, 2> words{
            0x30000000u | (group << 24) | (status << 20) | (unsigned(count) << 16), 0};
        for (unsigned i = 0; i < count; ++i)
            words[(i + 2) / 4] |= std::uint32_t(bytes[1 + offset + i]) << (8 * (3 - (i + 2) % 4));
        if (!emit(words)) return false;
        offset += count;
    } while (offset < payload);
    return true;
}
} // namespace u220::sysex
