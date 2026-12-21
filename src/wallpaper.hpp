#pragma once
#include "png_image.hpp"
#include <string>

namespace rift::eidos {
// An explicit local PNG. Read only at startup or a manual theme reload.
Image load_wallpaper(const std::string& path, std::string& error);
}
