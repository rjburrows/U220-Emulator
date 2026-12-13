#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

class Sysex7Assembler {
public:
    static constexpr std::size_t maxFrameSize = 266;
    enum class Result { pending, complete, invalid };

    // UMP SysEx7 carries up to six payload bytes per packet, without F0/F7.
    Result push(unsigned status, unsigned count, std::uint32_t first, std::uint32_t second) noexcept {
        constexpr unsigned complete = 0, start = 1, continuation = 2, end = 3;
        if (status > end || count > 6 || ((status == complete || status == start) && length != 0) ||
            ((status == continuation || status == end) && length == 0))
            return reject();

        if (status == complete || status == start) {
            data[0] = 0xf0;
            length = 1;
        }
        if (count > data.size() - length - 1) return reject();

        const std::uint8_t payload[]{std::uint8_t(first >> 8),   std::uint8_t(first),
                                     std::uint8_t(second >> 24), std::uint8_t(second >> 16),
                                     std::uint8_t(second >> 8),  std::uint8_t(second)};
        for (unsigned i = 0; i < count; ++i) {
            if (payload[i] >= 0x80) return reject();
            data[length++] = payload[i];
        }
        if (status != complete && status != end) return Result::pending;

        data[length] = 0xf7;
        frameLength = length + 1;
        length = 0;
        return Result::complete;
    }

    const std::uint8_t* bytes() const noexcept { return data.data(); }
    std::size_t size() const noexcept { return frameLength; }

private:
    Result reject() noexcept {
        length = 0;
        frameLength = 0;
        return Result::invalid;
    }

    std::array<std::uint8_t, maxFrameSize> data{};
    std::size_t length = 0;
    std::size_t frameLength = 0;
};
