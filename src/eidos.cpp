#include "eidos_draw.hpp"

namespace rift::eidos {
namespace {
// Draw symbolic icons rather than depending on a Nerd Font or an external theme.
void radio_icon(cairo_t* c, std::string_view icon, int x, int y, int size, Signal state, uint32_t rgba) {
    cairo_save(c);
    cairo_translate(c,x,y);
    cairo_scale(c,size/20.,size/20.);
    draw::color(c,rgba);
    cairo_set_line_width(c,1.8);
    cairo_set_line_cap(c,CAIRO_LINE_CAP_ROUND);
    cairo_set_line_join(c,CAIRO_LINE_JOIN_ROUND);
    if (icon == "wifi") {
        for (auto r : {4.,8.,12.}) {
            cairo_new_sub_path(c);
            cairo_arc(c,10,16,r,1.26*std::numbers::pi,1.74*std::numbers::pi);
        }
        cairo_stroke(c);
        cairo_arc(c,10,16,1.25,0,2*std::numbers::pi); cairo_fill(c);
    } else {
        cairo_move_to(c,5.5,5.5); cairo_line_to(c,14.5,14); cairo_line_to(c,10,18);
        cairo_line_to(c,10,2); cairo_line_to(c,14.5,6); cairo_line_to(c,5.5,14.5);
        cairo_stroke(c);
    }
    if (state == Signal::Off) {
        cairo_move_to(c,2,2); cairo_line_to(c,18,18); cairo_stroke(c);
    } else if (state == Signal::Unknown) {
        cairo_arc(c,17.5,16.5,1.5,0,2*std::numbers::pi); cairo_fill(c);
    }
    cairo_restore(c);
}
}
Panel render(int width, int height, const Style& style, std::size_t mapped, const std::vector<Widget>& widgets, std::size_t workspace, int* status_left) {
    if (width <= 0 || width > max_width || height < 1 || height > max_height)
        throw std::invalid_argument("invalid panel dimensions");
    draw::Canvas canvas(width,height);
    auto* cr = canvas.cr.get();
    draw::box(cr,{0,0,width,height},style.panel.radius,style.background);
    draw::path(cr,{0,0,width,height},style.panel.radius);
    cairo_clip(cr);
    const auto text = std::string("Rift   /   ") + std::to_string(workspace) + "   ·   " + std::to_string(mapped) + (mapped == 1 ? " window" : " windows");
    const auto pad = std::clamp(style.panel.padding,0,(width-1)/2);
    draw::Text label(cr,style.panel.font,style.panel.font_size);
    int end = width-pad;
    const int size = std::clamp(height-4,1,18);
    struct Slot { const Widget* widget; bool vector; int icon, text, width; };
    std::vector<Slot> slots;
    int total = 0;
    const int budget = std::max(0,(width-2*pad)*2/3);
    auto measure = [&](const std::string& value, int cap){
        if (value.empty()) return 0;
        label.size(label.font_size);
        pango_layout_set_width(label.layout.get(),-1);
        pango_layout_set_text(label.layout.get(),value.data(),static_cast<int>(value.size()));
        int measured{}; pango_layout_get_pixel_size(label.layout.get(),&measured,nullptr);
        return std::min(cap,measured);
    };
    for (const auto& widget : widgets) {
        bool vector = widget.icon=="wifi" || widget.icon=="bluetooth";
        const int iw = (vector || widget.image) ? size : measure(widget.icon,32);
        const int gap = iw && !widget.text.empty() ? 4 : 0;
        int available = budget-total-(slots.empty()?0:8);
        if (available < iw+gap || available <= 0) break;
        const int tw = std::min(measure(widget.text,150),available-iw-gap);
        Slot slot{&widget,vector,iw,tw,iw+gap+tw};
        if (!slot.width) continue;
        total += (slots.empty()?0:8) + slot.width;
        slots.push_back(slot);
    }
    int x = end - total;
    if(status_left)*status_left=slots.empty()?width:std::max(0,x-6);
    for (const auto& slot : slots) {
        const auto& item = *slot.widget;
        auto rgba = style.foreground;
        if (item.state != Signal::On) {
            auto alpha = (rgba&255)*(item.state == Signal::Off ? 68u : 48u)/100;
            rgba = (rgba&0xffffff00u)|alpha;
        }
        if (item.image) {
            cairo_save(cr); cairo_translate(cr,x,(height-size)/2);
            const int iw = cairo_image_surface_get_width(item.image.get()), ih = cairo_image_surface_get_height(item.image.get());
            if (iw > 0 && ih > 0) {
                cairo_scale(cr,double(size)/iw,double(size)/ih);
                cairo_set_source_surface(cr,item.image.get(),0,0);
                cairo_paint_with_alpha(cr,double(rgba&255)/255);
            }
            cairo_restore(cr);
        } else if (slot.vector) radio_icon(cr,item.icon,x,(height-size)/2,size,item.state,rgba);
        else if (slot.icon) label.label(item.icon,{x,0,slot.icon,height},rgba);
        if (slot.text) label.label(item.text,{x+slot.width-slot.text,0,slot.text,height},rgba);
        x += slot.width + 8;
    }
    if (!slots.empty()) end -= total+8;
    label.label(text,{pad,0,end-pad,height},style.foreground,style.panel.align);
    return canvas.finish();
}
}
