#pragma once

#include <cstdint>
#include <vector>

namespace osf {

constexpr int kBuildModeIconSize = 24;
constexpr int kBuildModeIconEditionCount = 2;
constexpr int kBuildModeIconToolCount = 5;
constexpr int kBuildModeIconModeCount = 4;

// The 0xFFRRGGBB pixels of an icon in engine/images/<edition>/build-modes (empty if it cannot be read). Edition: 0 DOS,
// 1 Windows, which has that edition's colors and flat icon faces. Tool: Paved Road, Dirt Road, Fence, Ditch, Trees.
// Mode: BuildMode order. The colors are fixed: the weather's palette does not touch them.
const std::vector<std::uint32_t>& BuildModeIcon(int edition, int tool, int mode);

} // namespace osf
