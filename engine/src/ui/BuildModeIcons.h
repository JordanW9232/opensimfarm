#pragma once

#include <cstdint>

namespace osf {

constexpr int kBuildModeIconWidth = 24;
constexpr int kBuildModeIconHeight = 24;
constexpr int kBuildModeIconModeCount = 4;
constexpr int kBuildModeIconToolCount = 5;

// Fixed 0xFFRRGGBB pixels of the PNGs in engine/images/build-modes, in tool order:
// Paved Road, Dirt Road, Fence, Ditch, Trees; and BuildMode order: Freeform, Straight, Fill, Outline.
// Each icon keeps the original beveled tile face and shows a 3 x 3 grid of simplified placed-tool micro-tiles.
// Generated at build time by tools/EmbedBuildModeIcons.cmake.
// Fixed true colours keep these icons independent of the weather/play palette.
extern const std::uint32_t
    kBuildModeIcons[kBuildModeIconToolCount][kBuildModeIconModeCount][kBuildModeIconWidth * kBuildModeIconHeight];

} // namespace osf
