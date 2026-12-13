#pragma once

#include <atomic>
#include <cstdint>

class PanelInput {
public:
    struct Update {
        std::uint16_t held = 0;
        std::uint16_t chord = 0;
        std::uint16_t cancelled = 0;
        std::uint16_t tap = 0;

        std::uint16_t keys() const noexcept {
            if (chord) return chord;
            return held ? held : tap;
        }
    };

    void set(std::uint16_t held, bool chord, std::uint16_t cancelled, std::uint16_t tap) noexcept {
        auto previous = packed.load(std::memory_order_relaxed);
        std::uint64_t next;
        do {
            auto state = unpack(previous);
            state.held = held;
            if (chord) state.chord = held;
            state.cancelled |= cancelled;
            // Keep one tap until it is consumed. Repeated gestures while
            // suspended must not combine into an unintended chord.
            if (tap) state.tap = tap;
            next = pack(state);
        } while (!packed.compare_exchange_weak(previous, next, std::memory_order_relaxed));
    }

    Update take() noexcept { return unpack(packed.fetch_and(0xffffu, std::memory_order_relaxed)); }
    void clear() noexcept { packed.store(0, std::memory_order_relaxed); }
    bool pending() const noexcept { return packed.load(std::memory_order_relaxed) != 0; }

private:
    static_assert(std::atomic<std::uint64_t>::is_always_lock_free);
    std::atomic<std::uint64_t> packed{0};

    static std::uint64_t pack(const Update& value) noexcept {
        return std::uint64_t(value.held) | (std::uint64_t(value.chord) << 16) |
               (std::uint64_t(value.cancelled) << 32) | (std::uint64_t(value.tap) << 48);
    }

    static Update unpack(std::uint64_t value) noexcept {
        return {std::uint16_t(value), std::uint16_t(value >> 16), std::uint16_t(value >> 32),
                std::uint16_t(value >> 48)};
    }
};
