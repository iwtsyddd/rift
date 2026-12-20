#include "eidos_draw.hpp"

namespace rift::eidos {
Panel render(int width, int height, const Style& style, std::size_t mapped) {
    if (width <= 0 || width > max_width || height < 1 || height > max_height)
        throw std::invalid_argument("invalid panel dimensions");
    draw::Canvas canvas(width,height);
    auto* cr = canvas.cr.get();
    draw::box(cr,{0,0,width,height},style.panel.radius,style.background);
    draw::path(cr,{0,0,width,height},style.panel.radius);
    cairo_clip(cr);
    const auto text = std::string("Rift   ·   ") + std::to_string(mapped) + (mapped == 1 ? " window" : " windows");
    const auto pad = std::clamp(style.panel.padding,0,(width-1)/2);
    draw::Text(cr,style.panel.font,style.panel.font_size).label(text,{pad,0,width-2*pad,height},
        style.foreground,style.panel.align);
    return canvas.finish();
}
}
