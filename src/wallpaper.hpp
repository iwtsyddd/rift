#pragma once
#include "png_image.hpp"
#include "wallpaper_style.hpp"
#include <cstdint>
#include <optional>
#include <string>
#include <sys/stat.h>
#include <vector>

namespace rift::eidos {
struct WallpaperFile {
    struct stat identity{};
    std::vector<unsigned char> png;
};
// Metadata-only fast path for a previously accepted snapshot. It never trusts a
// replacement path or a symlink, and never opens or decodes an unchanged file.
bool wallpaper_unchanged(const std::string& path, const struct stat& identity);
std::optional<WallpaperFile> read_wallpaper(const std::string& path, std::string& error);
Image decode_wallpaper(std::span<const unsigned char>, std::uint32_t color, std::string& error,
                       WallpaperQuality quality = WallpaperQuality::Original);
}
