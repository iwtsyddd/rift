#pragma once
#include <cstdint>
#include <string>

namespace rift::eidos {
enum class WallpaperQuality { Original, Economy };
struct WallpaperStyle {
    std::string path; // Local PNG relative to style.lua, or an absolute path.
    std::uint32_t color = 0x000000ff;
    WallpaperQuality quality = WallpaperQuality::Original;
    bool operator==(const WallpaperStyle&) const = default;
};
}
