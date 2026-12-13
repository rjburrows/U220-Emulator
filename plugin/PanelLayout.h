#pragma once

#include <array>

namespace u220::panel {
inline constexpr int rackWidth = 1440, faceplateTop = 54, faceplateHeight = 148;
inline constexpr int footerTop = faceplateTop + faceplateHeight + 7, closedHeight = 232;

inline constexpr int lcdLeft = 375, lcdTop = 28, lcdWidth = 405, lcdHeight = 98;
inline constexpr float lcdCellPitch = 14.9f;
inline constexpr float lcdTextLeft = lcdLeft + (lcdWidth - (23 * lcdCellPitch + 15)) / 2;

inline constexpr int buttonsLeft = lcdLeft + lcdWidth + 37;
inline constexpr std::array<int, 6> buttonColumns{buttonsLeft,       buttonsLeft + 54,  buttonsLeft + 124,
                                                  buttonsLeft + 178, buttonsLeft + 234, buttonsLeft + 288};
// Center the two key rows together with the legends above them.
inline constexpr int topRow = 48, bottomRow = 100, keyWidth = 50, keyHeight = 24;

inline constexpr int midiLabelTop = 19;
inline constexpr int midiLedX = 1368, midiLedY = faceplateTop + midiLabelTop + 28;
} // namespace u220::panel
