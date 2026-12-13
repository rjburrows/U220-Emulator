#pragma once
#include "roms.h"
#include <string>
namespace u220 {
struct Checkpoint {
    std::string reason,operation;
    unsigned pc=0x2080,address=0,value=0;
    std::uint64_t ticks=0,instructions=0;
};
// Reset-only hypothesis: lower 64KiB is visible at reset. No U110 I/O mappings.
Checkpoint resetProbe(const u110::Bytes&, std::uint64_t ticks=120000,
                      std::uint64_t instructions=10000);
std::string describe(const Checkpoint&);
// Storage order only; this is not a silicon wave address mapping.
u110::Bytes concatenateWaves(const std::vector<u110::Bytes>&);
}
