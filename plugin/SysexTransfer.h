#pragma once
#include <atomic>
#include <cstdint>

namespace u220::sysex {
// The high 32 bits bind progress to one replay. An old callback cannot
// increment the count of a newer file, even if the user resets mid-frame.
struct FileTransfer {
    std::atomic<std::uint64_t> active{0}, progress{0}, finished{0}, failed{0};
    std::uint32_t serial = 0; // Control mutex. Publish active after queuing the request.

    std::uint64_t prepare() noexcept {
        if (++serial == 0) ++serial;
        progress.store(std::uint64_t(serial) << 32);
        return serial;
    }

    // The firmware owner wakes the worker only at a terminal event.
    bool finish(std::uint64_t id, bool accepted, bool last) noexcept {
        if (!id || id != active.load()) return false;
        if (!accepted) {
            failed.store(id);
            return true;
        }
        auto count = progress.load(std::memory_order_relaxed);
        do {
            if (count >> 32 != id) return false;
        } while (!progress.compare_exchange_weak(count, count + 1, std::memory_order_relaxed));
        if (last) finished.store(id);
        return last;
    }
};
} // namespace u220::sysex
