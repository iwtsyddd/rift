#pragma once
#include "catalog_files.hpp"
#include <cairo.h>
#include <memory>
#include <string_view>

namespace rift::eidos {
using AppIcon = std::shared_ptr<cairo_surface_t>;
AppIcon load_app_icon(std::string_view, const std::vector<files::Root>&);
}
