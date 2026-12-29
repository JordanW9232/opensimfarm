#pragma once

#include <cstdint>

namespace osf {

constexpr int kBuildModeIconWidth = 24;
constexpr int kBuildModeIconHeight = 24;
constexpr int kBuildModeIconModeCount = 4;
constexpr int kBuildModeIconToolCount = 5;
constexpr int kBuildModeIconEditionCount = 2;

// Fixed 0xFFRRGGBB pixels of the PNGs in engine/images/<edition>/build-modes: the DOS edition's set (dos), then the
// Windows edition's (windows), which has that edition's colors and flat icon faces. Each is in tool order:
// Paved Road, Dirt Road, Fence, Ditch, Trees; and BuildMode order: Freeform, Straight, Fill, Outline.
// Each icon keeps its edition's tile face and shows a 3 x 3 grid of simplified placed-tool micro-tiles.
// Generated at build time by tools/EmbedBuildModeIcons.cmake.
// Fixed true colours keep these icons independent of the weather/play palette.
extern const std::uint32_t kBuildModeIcons[kBuildModeIconEditionCount][kBuildModeIconToolCount][kBuildModeIconModeCount]
                                          [kBuildModeIconWidth * kBuildModeIconHeight];

} // namespace osf
