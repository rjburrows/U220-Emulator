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
    std::string loadError; // Runtime diagnostics only. Never written to session data.
};
using PcmCardSlots = std::array<PcmCardSlot, pcmCardSlotCount>;
std::shared_ptr<const u110::Bytes> decodeCard(const std::string&, const u110::Bytes&);
// All shared images are in native wave address order.
using CardImages = std::array<std::shared_ptr<const u110::Bytes>, pcmCardSlotCount>;

struct CardAssignment {
    std::array<char, maxCardPathBytes + 1> path{};
    std::array<char, 65> sha256{};
    unsigned number = 0;
    bool mounted = false;
};
using CardAssignments = std::array<CardAssignment, pcmCardSlotCount>;

struct CardMedia {
    CardImages banks; // Decoded independently, reusable in either slot.
    CardAssignments assignments;
    unsigned present = 0;
    std::uint64_t revision = 0;
};

std::string_view pcmCardLibrary(unsigned number);
bool validPcmCardPath(const std::string&);
CardImages prepareCards(PcmCardSlots&, CardImages = {}, std::optional<unsigned> changed = {});
CardAssignments packCards(const PcmCardSlots&) noexcept;
PcmCardSlots unpackCards(const CardAssignments&);
}
