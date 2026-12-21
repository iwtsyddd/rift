#pragma once
#include <cairo.h>
#include <memory>
#include <span>

namespace rift::eidos {
using Image = std::shared_ptr<cairo_surface_t>;
// Caller bounds compressed input and chooses limits for the decoded surface.
Image decode_png(std::span<const unsigned char>, unsigned max_side, unsigned max_pixels);
}
