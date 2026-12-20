#include "eidos.hpp"
#include <pango/pangocairo.h>
#include <algorithm>
#include <memory>
#include <stdexcept>
#include <string>

namespace rift::eidos {
static void color(cairo_t* c, std::uint32_t rgba) {
    cairo_set_source_rgba(c, (rgba >> 24) / 255., ((rgba >> 16) & 255) / 255.,
                          ((rgba >> 8) & 255) / 255., (rgba & 255) / 255.);
}
Panel render(int width, int height, const Style& style, std::size_t mapped) {
    if (width <= 0 || width > max_width || height < 1 || height > max_height)
        throw std::invalid_argument("invalid panel dimensions");
    Panel p{width, height, std::vector<std::uint32_t>(std::size_t(width) * height)};
    std::unique_ptr<cairo_surface_t, decltype(&cairo_surface_destroy)> s{
        cairo_image_surface_create_for_data(reinterpret_cast<unsigned char*>(p.argb.data()),
        CAIRO_FORMAT_ARGB32, width, height, width * 4), cairo_surface_destroy};
    std::unique_ptr<cairo_t, decltype(&cairo_destroy)> cr{cairo_create(s.get()), cairo_destroy};
    color(cr.get(), style.background);
    cairo_paint(cr.get());
    std::unique_ptr<PangoLayout, decltype(&g_object_unref)> layout{pango_cairo_create_layout(cr.get()), g_object_unref};
    std::unique_ptr<PangoFontDescription, decltype(&pango_font_description_free)> font{
        pango_font_description_from_string("Sans Medium"), pango_font_description_free};
    pango_font_description_set_absolute_size(font.get(), 13 * PANGO_SCALE);
    pango_layout_set_font_description(layout.get(), font.get());
    const auto text = std::string("Rift   ·   ") + std::to_string(mapped) + (mapped == 1 ? " window" : " windows");
    pango_layout_set_text(layout.get(), text.c_str(), -1);
    int h{};
    pango_layout_get_pixel_size(layout.get(), nullptr, &h);
    cairo_move_to(cr.get(), 10, (height - h) / 2);
    color(cr.get(), style.foreground);
    pango_cairo_show_layout(cr.get(), layout.get());
    cairo_surface_flush(s.get());
    for (auto status : {cairo_status(cr.get()), cairo_surface_status(s.get())})
        if (status != CAIRO_STATUS_SUCCESS) throw std::runtime_error(cairo_status_to_string(status));
    return p;
}
}
