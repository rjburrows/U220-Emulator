#pragma once
#include "engine.h"
#include <array>
#include <atomic>
struct SoundSource {
    std::array<char, u220::romPathCapacity> directory{};
    unsigned revision = 2;
    std::uint64_t generation = 0;
    float gain = .75f;
};
struct SoundSnapshot {
    SoundSource source;
    u220::BatteryImage memory{};
    u220::CardAssignments cards{};
    std::uint64_t cardRevision = 0;
    u220::BatteryPageRevisions pageRevisions{};
};
struct PanelDisplay {
    u220::Lcd lcd;
    bool midiLed = false;
};
// One audio writer, multiple readers. Bounded attempts; no reader can overlap a
// claimed write buffer. No heap allocation, locks, waiting or object reclamation.
template <class Value> class SnapshotMailbox {
    static_assert(std::atomic<int>::is_always_lock_free,
                  "Native state exchange requires lock-free integer atomics");

    static constexpr int slotCount = 3;
    static constexpr int noPublication = -1;
    static constexpr int writerClaim = -1;
    static constexpr int maxReadersPerSlot = 64;
    static constexpr unsigned maxReadAttempts = 6;

    struct Slot {
        Value value;
        mutable std::atomic<int> readers{0};
    };
    std::array<Slot, slotCount> slots;
    std::atomic<int> published{noPublication};

public:
    template <class Write> bool publish(Write&& write) noexcept {
        const int previous = published.load(std::memory_order_seq_cst);
        for (int index = 0; index < slotCount; ++index) {
            if (index == previous) continue;

            auto& slot = slots[index];
            int empty = 0;
            if (!slot.readers.compare_exchange_strong(empty, writerClaim, std::memory_order_seq_cst)) continue;

            // The writer has exclusive access until it releases the claim.
            write(slot.value);
            slot.readers.store(0, std::memory_order_seq_cst);
            published.store(index, std::memory_order_seq_cst);
            return true;
        }
        return false;
    }

    bool hasValue() const noexcept { return published.load(std::memory_order_acquire) >= 0; }

    template <class Read> bool read(Read&& readValue) const noexcept {
        for (unsigned attempt = 0; attempt < maxReadAttempts; ++attempt) {
            const int index = published.load(std::memory_order_seq_cst);
            if (index == noPublication) return false;

            const auto& slot = slots[index];
            auto& count = slot.readers;
            int readers = count.load(std::memory_order_seq_cst);
            if (readers == writerClaim || readers >= maxReadersPerSlot ||
                !count.compare_exchange_strong(readers, readers + 1, std::memory_order_seq_cst))
                continue;

            // Publication may have moved while the reader was claiming the slot.
            // A claimed slot stays protected until the reader releases it.
            if (index != published.load(std::memory_order_seq_cst)) {
                count.fetch_sub(1, std::memory_order_seq_cst);
                continue;
            }

            readValue(slot.value);
            count.fetch_sub(1, std::memory_order_seq_cst);
            return true;
        }
        return false;
    }
};
