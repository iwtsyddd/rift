#pragma once
#include "png_image.hpp"
#include <cstdint>
#include <string>

namespace rift::eidos {
// Read at startup/manual reload and flatten against the solid desktop color.
Image load_wallpaper(const std::string& path, std::uint32_t color, std::string& error);
}
