#pragma once
#include "eidos.hpp"
#include <pango/pangocairo.h>
#include <algorithm>
#include <memory>
#include <numbers>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace rift::eidos::draw {
inline void color(cairo_t* c, std::uint32_t rgba) {
    cairo_set_source_rgba(c, (rgba >> 24) / 255., ((rgba >> 16) & 255) / 255.,
                          ((rgba >> 8) & 255) / 255., (rgba & 255) / 255.);
}
inline void path(cairo_t* c, Rect r, int radius) {
    const double x = r.x, y = r.y, w = r.width, h = r.height;
    const auto cr = std::clamp(double(radius), 0., std::min(w,h)/2);
    if (!cr) { cairo_rectangle(c,x,y,w,h); return; }
    constexpr auto q = std::numbers::pi / 2;
    cairo_new_sub_path(c);
    cairo_arc(c,x+w-cr,y+cr,cr,-q,0);
    cairo_arc(c,x+w-cr,y+h-cr,cr,0,q);
    cairo_arc(c,x+cr,y+h-cr,cr,q,2*q);
    cairo_arc(c,x+cr,y+cr,cr,2*q,3*q);
    cairo_close_path(c);
}
inline void box(cairo_t* c, Rect r, int radius, std::uint32_t rgba) {
    path(c,r,radius);
    color(c,rgba);
    cairo_fill(c);
}
inline void frame(cairo_t* c, Rect r, int radius, int width, std::uint32_t fill, std::uint32_t border) {
    const auto inset = Rect{r.x+width,r.y+width,r.width-2*width,r.height-2*width};
    const auto ir = std::max(0,radius-width);
    if (!width) { box(c,r,radius,fill); return; }
    // Draw the disjoint interior and ring for independent alpha values.
    box(c,inset,ir,fill);
    cairo_set_fill_rule(c,CAIRO_FILL_RULE_EVEN_ODD);
    path(c,r,radius);
    path(c,inset,ir);
    color(c,border);
    cairo_fill(c);
    cairo_set_fill_rule(c,CAIRO_FILL_RULE_WINDING);
}
struct Canvas {
    Panel pixels;
    std::unique_ptr<cairo_surface_t, decltype(&cairo_surface_destroy)> surface;
    std::unique_ptr<cairo_t, decltype(&cairo_destroy)> cr;

    Canvas(int w, int h) :
        pixels{w,h,std::vector<std::uint32_t>(std::size_t(w)*h)},
        surface{cairo_image_surface_create_for_data(reinterpret_cast<unsigned char*>(pixels.argb.data()),
                  CAIRO_FORMAT_ARGB32,w,h,w*4),cairo_surface_destroy},
        cr{cairo_create(surface.get()),cairo_destroy} {}

    Panel finish() {
        cairo_surface_flush(surface.get());
        for (auto status : {cairo_status(cr.get()),cairo_surface_status(surface.get())})
            if (status != CAIRO_STATUS_SUCCESS) throw std::runtime_error(cairo_status_to_string(status));
        return std::move(pixels);
    }
};
struct Text {
    cairo_t* cr;
    std::unique_ptr<PangoLayout, decltype(&g_object_unref)> layout;
    std::unique_ptr<PangoFontDescription, decltype(&pango_font_description_free)> font;
    int font_size;
    bool absolute;

    Text(cairo_t* c, const std::string& spec, int px = 0) : cr(c),
        layout{pango_cairo_create_layout(c),g_object_unref},
        font{pango_font_description_from_string(spec.c_str()),pango_font_description_free},
        font_size(std::min(64*PANGO_SCALE,px ? px*PANGO_SCALE : pango_font_description_get_size(font.get()))),
        absolute(px || pango_font_description_get_size_is_absolute(font.get())) {
        pango_layout_set_single_paragraph_mode(layout.get(),TRUE);
    }
    void size(int target) {
        if (target && absolute) pango_font_description_set_absolute_size(font.get(),target);
        else if (target) pango_font_description_set_size(font.get(),target);
        else pango_font_description_unset_fields(font.get(),PANGO_FONT_MASK_SIZE);
        pango_layout_set_font_description(layout.get(),font.get());
    }
    bool fits(std::string_view text, int width) {
        size(font_size);
        pango_layout_set_width(layout.get(),-1);
        pango_layout_set_text(layout.get(),text.data(),static_cast<int>(text.size()));
        int measured{};
        pango_layout_get_pixel_size(layout.get(),&measured,nullptr);
        return measured<=width;
    }
    void label(std::string_view text, Rect r, std::uint32_t rgba, Align align = Align::Start,
               PangoEllipsizeMode ellipsize = PANGO_ELLIPSIZE_END) {
        if (r.width < 1 || r.height < 1) return;
        size(font_size);
        pango_layout_set_ellipsize(layout.get(),ellipsize);
        pango_layout_set_width(layout.get(),r.width*PANGO_SCALE);
        pango_layout_set_alignment(layout.get(),align == Align::Center ? PANGO_ALIGN_CENTER :
            align == Align::End ? PANGO_ALIGN_RIGHT : PANGO_ALIGN_LEFT);
        pango_layout_set_text(layout.get(),text.data(),static_cast<int>(text.size()));
        int measured{};
        pango_layout_get_pixel_size(layout.get(),nullptr,&measured);
        if (measured > r.height) {
            // Use Pango's resolved size for family-only descriptions.
            const auto* inherited = pango_context_get_font_description(pango_layout_get_context(layout.get()));
            const auto target = font_size ? font_size : pango_font_description_get_size(inherited);
            const int fitted = int(int64_t(target)*r.height/measured);
            if (fitted < 7*PANGO_SCALE) return;
            size(fitted);
            pango_layout_get_pixel_size(layout.get(),nullptr,&measured);
        }
        cairo_save(cr);
        cairo_rectangle(cr,r.x,r.y,r.width,r.height);
        cairo_clip(cr);
        cairo_move_to(cr,r.x,r.y+std::max(0,r.height-measured)/2);
        color(cr,rgba);
        pango_cairo_show_layout(cr,layout.get());
        cairo_restore(cr);
    }
};
}
