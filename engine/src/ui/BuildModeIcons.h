#pragma once

#include <cstdint>

namespace osf {

constexpr int kBuildModeIconWidth = 24;
constexpr int kBuildModeIconHeight = 24;
constexpr int kBuildModeIconCount = 4;

// Fixed 0xFFRRGGBB pixels of the PNGs in engine/images/build-modes, in BuildMode order:
// Freeform, Straight, Fill, Outline. Generated at build time by tools/EmbedBuildModeIcons.cmake.
// Fixed true colours keep these icons independent of the weather/play palette.
extern const std::uint32_t kBuildModeIcons[kBuildModeIconCount][kBuildModeIconWidth * kBuildModeIconHeight];

} // namespace osf
