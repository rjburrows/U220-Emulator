#pragma once

#include <array>
#include <string_view>

namespace u220::panel {
inline constexpr int rackWidth = 1440, faceplateTop = 54, faceplateHeight = 148;
inline constexpr int footerTop = faceplateTop + faceplateHeight + 7, closedHeight = 232;

inline constexpr int lcdLeft = 375, lcdTop = 28, lcdWidth = 405, lcdHeight = 98;
inline constexpr float lcdCellPitch = 14.9f;
inline constexpr float lcdTextLeft = lcdLeft + (lcdWidth - (23 * lcdCellPitch + 15)) / 2;

// Firmware blanks the separator while changing patches. NUL is padding
// in the name field but a live MIDI activity glyph on the RX row.
inline constexpr bool playNameCell(std::string_view heading, int row, int col) noexcept {
    if (row != 0 || col < 6 || col >= 18 || heading.size() < 6) return false;
    const auto prefix = heading.substr(0, 2);
    return (prefix == "P-" && (heading[4] == ':' || heading[4] == ' ')) ||
           (prefix == "T-" && (heading[5] == ':' || heading[5] == ' '));
}

inline constexpr std::size_t editNameStart(std::string_view line) noexcept {
    // The part selector blinks the three digits, leaving the name at column 13.
    if (line.substr(0, 8) == "Timbr=T-" && line.size() >= 12 && line[11] == ':') return 12;
    const auto label = line.find("Name=");
    return label == std::string_view::npos ? label : label + 5;
}

inline constexpr int buttonsLeft = lcdLeft + lcdWidth + 37;
inline constexpr std::array<int, 6> buttonColumns{buttonsLeft,       buttonsLeft + 54,  buttonsLeft + 124,
                                                  buttonsLeft + 178, buttonsLeft + 234, buttonsLeft + 288};
// Center the two key rows together with the legends above them.
inline constexpr int topRow = 48, bottomRow = 100, keyWidth = 50, keyHeight = 24;

inline constexpr int midiLabelTop = 19;
inline constexpr int midiLedX = 1368, midiLedY = faceplateTop + midiLabelTop + 28;
} // namespace u220::panel
