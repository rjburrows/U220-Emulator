#pragma once

#include "Sysex7Assembler.h"

namespace u220::sysex {
struct OutputByte {
    std::uint64_t generation = 0, epoch = 0;
    std::uint8_t value = 0;
};

class OutputFrame {
public:
    std::array<std::uint8_t, Sysex7Assembler::maxFrameSize> bytes{};
    unsigned size = 0;

    enum class Result { partial, complete, overflow };
    Result append(const OutputByte& byte) {
        if (byte.value >= 0xf8) return Result::partial;
        if (byte.value == 0xf0) {
            size = 0;
            generation = byte.generation;
            epoch = byte.epoch;
        } else if (!size) {
            return Result::partial;
        }
        if (generation != byte.generation || epoch != byte.epoch) {
            size = 0;
            return Result::partial;
        }
        if (size == bytes.size()) {
            size = 0;
            return Result::overflow;
        }
        bytes[size++] = byte.value;
        return byte.value == 0xf7 ? Result::complete : Result::partial;
    }

    void clear() noexcept { size = 0; }

private:
    std::uint64_t generation = 0, epoch = 0;
};
} // namespace u220::sysex
