#include "launcher.hpp"
#include <pango/pangocairo.h>
#include <stdexcept>

namespace rift::eidos {
Panel render_launcher(int width, int height, const Style& style, std::string_view query,
                      std::span<const std::string_view> names, std::size_t selected, bool failed) {
    Panel out{width,height,std::vector<std::uint32_t>(std::size_t(width)*height)};
    std::unique_ptr<cairo_surface_t,decltype(&cairo_surface_destroy)> surface{
        cairo_image_surface_create_for_data(reinterpret_cast<unsigned char*>(out.argb.data()),
        CAIRO_FORMAT_ARGB32,width,height,width*4),cairo_surface_destroy};
    std::unique_ptr<cairo_t,decltype(&cairo_destroy)> cr{cairo_create(surface.get()),cairo_destroy};
    auto rect = [&](unsigned rgb,int x,int y,int w,int h) {
        cairo_set_source_rgb(cr.get(),(rgb>>16)/255.,((rgb>>8)&255)/255.,(rgb&255)/255.);
        cairo_rectangle(cr.get(),x,y,w,h); cairo_fill(cr.get());
    };
    rect(0x515969,0,0,width,height);
    rect(style.background>>8,1,1,width-2,height-2);
    rect(0x101217,10,10,width-20,34);
    std::unique_ptr<PangoLayout,decltype(&g_object_unref)> layout{pango_cairo_create_layout(cr.get()),g_object_unref};
    std::unique_ptr<PangoFontDescription,decltype(&pango_font_description_free)> font{
        pango_font_description_from_string("Sans Medium"),pango_font_description_free};
    pango_layout_set_font_description(layout.get(),font.get());
    pango_layout_set_single_paragraph_mode(layout.get(),TRUE);
    pango_layout_set_ellipsize(layout.get(),PANGO_ELLIPSIZE_END);
    pango_layout_set_width(layout.get(),(width-40)*PANGO_SCALE);
    auto label = [&](std::string_view s,int y,unsigned rgb) {
        cairo_set_source_rgb(cr.get(),(rgb>>16)/255.,((rgb>>8)&255)/255.,(rgb&255)/255.);
        pango_layout_set_text(layout.get(),s.data(),static_cast<int>(s.size()));
        cairo_move_to(cr.get(),20,y); pango_cairo_show_layout(cr.get(),layout.get());
    };
    label(query.empty() ? "Search applications" : query,18,query.empty()?0xafb9c9:0xffffff);
    if (names.empty()) label("No matching applications",59,style.foreground>>8);
    const auto rows = static_cast<std::size_t>((height-74)/28);
    const auto offset = selected >= rows ? selected+1-rows : 0;
    for (std::size_t i=offset; i<names.size() && i-offset<rows; ++i) {
        const int y = 52+28*static_cast<int>(i-offset);
        if (i==selected) rect(0x334663,10,y,width-20,26);
        label(names[i],y+3,i==selected?0xffffff:style.foreground>>8);
    }
    label(failed ? "Could not launch  ·  see Rift log" : "↑↓  Select     Enter  Open     Esc  Close",
          height-29,failed?0xffab8b:style.foreground>>8);
    cairo_surface_flush(surface.get());
    for (auto s : {cairo_status(cr.get()),cairo_surface_status(surface.get())})
        if (s != CAIRO_STATUS_SUCCESS) throw std::runtime_error(cairo_status_to_string(s));
    return out;
}
}
