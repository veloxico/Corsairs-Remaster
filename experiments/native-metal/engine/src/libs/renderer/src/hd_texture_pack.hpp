#pragma once

#include "shared/hd_asset_pack.hpp"

#include <algorithm>
#include <cstdint>
#include <filesystem>

#include <sys/sysctl.h>

namespace storm::renderer
{
inline const std::filesystem::path *FindHdTexture(const char *path)
{
    static const HdAssetPack pack("resource/textures/", "STORM_HD_TEXTURES", "TexturesHD");
    return pack.Find(path);
}

// Extra memory the pack may hold at once: 1/12 of RAM, at most 4 GB. The 4096
// px levels stop at half of it, so a scene full of big hulls cannot crowd out
// the smaller textures seen up close.
inline bool HdTextureFits(uint64_t used, uint32_t bytes, int32_t largestSide)
{
    static const uint64_t budget = [] {
        uint64_t ram = 0;
        size_t size = sizeof(ram);
        if (sysctlbyname("hw.memsize", &ram, &size, nullptr, 0) != 0)
            ram = 8ull << 30;
        return std::min<uint64_t>(ram / 12, 4ull << 30);
    }();
    return used + bytes <= (largestSide > 2048 ? budget / 2 : budget);
}
} // namespace storm::renderer
