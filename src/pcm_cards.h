#pragma once

#include "roms.h"
#include <array>
#include <memory>
#include <optional>
#include <string_view>

namespace u220 {
inline constexpr unsigned pcmCardSlotCount = 2;
inline constexpr unsigned pcmCardSize = 0x80000;
inline constexpr unsigned maxCardPathBytes = 4096;
inline constexpr std::array<unsigned, pcmCardSlotCount> cardWavePlacement{0x280000, 0x380000};

struct PcmCardSlot {
    std::string path, sha256;
    unsigned number = 0;
    bool mounted = false;
    std::string loadError; // Runtime diagnostic only.
    bool reversedPages = false; // Detected at load time, not serialized.
    const char* layout() const noexcept {
        if (!mounted) return path.empty() ? "Empty" : "Unavailable";
        return reversedPages ? "Raw reversed A8-A15" : "Raw standard";
    }
};
using PcmCardSlots = std::array<PcmCardSlot, pcmCardSlotCount>;
std::shared_ptr<const u110::Bytes> decodeCard(const std::string&, const u110::Bytes&);
// All shared images are in native wave address order.
using CardImages = std::array<std::shared_ptr<const u110::Bytes>, pcmCardSlotCount>;

struct CardAssignment {
    std::array<char, maxCardPathBytes + 1> path{};
    std::array<char, 65> sha256{};
    unsigned number = 0;
    bool mounted = false, reversedPages = false;
};
using CardAssignments = std::array<CardAssignment, pcmCardSlotCount>;

struct CardMedia {
    CardImages banks; // Decoded independently, reusable in either slot.
    CardAssignments assignments;
    unsigned present = 0;
    std::uint64_t revision = 0;
};

// Saved catalogue identity is distinct from firmware Tone Media for SPLA-01.
inline constexpr unsigned spla01 = 101;
inline constexpr unsigned toneMedia(unsigned id) { return id == spla01 ? 1 : id; }
inline bool mediaConflict(const PcmCardSlot& a, const PcmCardSlot& b) {
    return a.number && b.number && a.number != b.number && toneMedia(a.number) == toneMedia(b.number);
}
std::string_view pcmCardLibrary(unsigned number);
bool validSavedCardPath(const std::string&);
bool validPcmCardPath(const std::string&);
u110::Bytes readPcmCard(PcmCardSlot&);
CardImages prepareCards(PcmCardSlots&, CardImages = {}, std::optional<unsigned> changed = {});
CardAssignments packCards(const PcmCardSlots&) noexcept;
PcmCardSlots unpackCards(const CardAssignments&);
}
