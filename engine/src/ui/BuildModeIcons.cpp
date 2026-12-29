// OpenSimFarm - an open re-implementation of SimFarm. Copyright (c) 2026 OpenSimFarm developers.
// Licensed under the GNU General Public License version 3 (see LICENSE.txt).
#include "ui/BuildModeIcons.h"

#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wconversion"
#pragma GCC diagnostic ignored "-Wsign-conversion"
#pragma GCC diagnostic ignored "-Wshadow"
#endif
#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#include "third_party/stb_image.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

namespace osf {

struct BuiltinImage { const unsigned char* data; unsigned long size; };
extern const BuiltinImage kBuiltinImages[];
extern const int kBuiltinImageCount;

namespace {

std::vector<std::uint32_t> Decode(const BuiltinImage& icon)
{
    int w = 0, h = 0, channels = 0;
    unsigned char* rgb = stbi_load_from_memory(icon.data, static_cast<int>(icon.size), &w, &h, &channels, 3);
    std::vector<std::uint32_t> pixels;
    if (rgb && w == kBuildModeIconSize && h == kBuildModeIconSize)
        for (int i = 0; i < w * h; ++i)
            pixels.push_back(0xFF000000u | static_cast<std::uint32_t>(rgb[i * 3] << 16 | rgb[i * 3 + 1] << 8 | rgb[i * 3 + 2]));
    stbi_image_free(rgb);
    return pixels;
}

} // namespace

const std::vector<std::uint32_t>& BuildModeIcon(int edition, int tool, int mode)
{
    static const std::vector<std::vector<std::uint32_t>> icons = [] {
        std::vector<std::vector<std::uint32_t>> all(kBuildModeIconEditionCount * kBuildModeIconToolCount * kBuildModeIconModeCount);
        for (int i = 0; i < kBuiltinImageCount && i < static_cast<int>(all.size()); ++i)
            all[i] = Decode(kBuiltinImages[i]);
        return all;
    }();
    return icons[(edition * kBuildModeIconToolCount + tool) * kBuildModeIconModeCount + mode];
}

} // namespace osf
