#pragma once

#include <cstddef>

namespace u220 {
// Drain at most one full firmware transmit ring per audio slice or worker pass.
inline constexpr std::size_t midiTransmitCapacity = 4096;
inline constexpr std::size_t midiReceiveCapacity = 2048;
} // namespace u220
