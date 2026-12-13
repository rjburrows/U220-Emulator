#pragma once
#include "NativeSysexPorts.h"
#include "SysexOutputFrame.h"
#include <algorithm>
#include <cstring>
namespace u220::sysex {
using Packet = NativeSysexPorts::Packet;
constexpr unsigned queueCapacity = 128;
constexpr unsigned fileQueueCapacity = 8;
template <unsigned Capacity> class PacketQueue {
    using T = Packet;
    static_assert(std::atomic<unsigned>::is_always_lock_free, "Native MIDI FIFO needs lock-free counters");
    std::array<T, Capacity> slots{};
    static void copy(T& dest, const T& src) noexcept {
        dest.size = src.size;
        dest.generation = src.generation;
        dest.epoch = src.epoch;
        dest.file = src.file;
        dest.last = src.last;
        std::memcpy(dest.bytes.data(), src.bytes.data(), src.size);
    }
    std::atomic<unsigned> read{0}, write{0};

public:
    bool push(const T& value) noexcept {
        const auto w = write.load(std::memory_order_relaxed);
        if (w - read.load(std::memory_order_acquire) >= Capacity) return false;
        if (value.size > value.bytes.size()) return false;
        copy(slots[w % Capacity], value);
        write.store(w + 1, std::memory_order_release);
        return true;
    }

    bool pop(T& value) noexcept {
        const auto r = read.load(std::memory_order_relaxed);
        if (r == write.load(std::memory_order_acquire)) return false;
        copy(value, slots[r % Capacity]);
        read.store(r + 1, std::memory_order_release);
        return true;
    }

    bool empty() const noexcept {
        return read.load(std::memory_order_relaxed) == write.load(std::memory_order_acquire);
    }

    // The input port must be stopped before resetting both cursors.
    void clearStopped() noexcept {
        read.store(0);
        write.store(0);
    }
};

// SPSC ring. A tag describes 64 consecutive slots. On a tag change the
// producer marks the unused tail, and the consumer skips to the next tag.
class OutputQueue {
    static constexpr unsigned capacity = 32768, width = 64;
    struct Tag {
        std::uint64_t generation, epoch;
    };
    std::array<Tag, capacity / width> tags{};
    std::array<std::uint16_t, capacity> values{};
    std::atomic<unsigned> read{0}, write{0};

public:
    bool push(const std::uint8_t* bytes, std::size_t size, Tag tag) noexcept {
        auto w = write.load(std::memory_order_relaxed);
        const auto offset = w % width;
        const auto& last = tags[w % capacity / width];
        const bool skip = offset && (last.generation != tag.generation || last.epoch != tag.epoch);
        auto next = skip ? w + width - offset : w;
        // Reuse a tag only after the consumer has released its entire chunk.
        const auto oldest = read.load(std::memory_order_acquire) & ~(width - 1);
        if (next - oldest >= capacity) return false;
        if (skip) values[w % capacity] = 256;
        const auto count = std::min(size, std::size_t(capacity - (next - oldest)));
        for (std::size_t i = 0; i < count; ++i, ++next) {
            if (next % width == 0) tags[next % capacity / width] = tag;
            values[next % capacity] = bytes[i];
        }
        write.store(next, std::memory_order_release);
        return count == size;
    }
    bool pop(OutputByte& byte) noexcept {
        auto r = read.load(std::memory_order_relaxed);
        if (r == write.load(std::memory_order_acquire)) return false;
        if (values[r % capacity] == 256) r += width - r % width;
        const auto tag = tags[r % capacity / width];
        byte = {tag.generation, tag.epoch, static_cast<std::uint8_t>(values[r % capacity])};
        read.store(r + 1, std::memory_order_release);
        return true;
    }
    bool empty() const noexcept {
        return read.load(std::memory_order_relaxed) == write.load(std::memory_order_acquire);
    }
};
} // namespace u220::sysex
