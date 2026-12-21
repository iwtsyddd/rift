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
std::uint32_t subdued(std::uint32_t ink, unsigned percent) {
    return (ink & 0xffffff00u) | ((ink & 255)*percent/100);
}
// A single geometry pass drives both paint and clicks. Give the strip priority
// over secondary labels; on tiny outputs the surviving cell advances cyclically.
void desk_strip(cairo_t* cr, draw::Text& label, Rect area, const Style& style,
               const DeskState& state, PanelTargets& targets) {
    const int count=static_cast<int>(workspace_count), active=static_cast<int>(state.active);
    const int h=std::min(32,area.height-6);
    if (h<8 || area.width<12) return;
    const auto& p=style.panel;
    const int gap=2, ideal=std::clamp(p.font_size+13,22,44);
    const int min_cell=std::clamp(p.font_size+4,18,32);
    const int n=std::clamp((area.width+gap)/(min_cell+gap),1,count);
    const int cell=std::min(ideal,(area.width-(n-1)*gap)/n);
    const int strip=n*cell+(n-1)*gap;
    auto windows=std::to_string(state.mapped[state.active])+(state.mapped[state.active]==1?" window":" windows");
    auto text_width=[&](std::string_view t) {
        label.size(label.font_size);
        pango_layout_set_width(label.layout.get(),-1);
        pango_layout_set_text(label.layout.get(),t.data(),static_cast<int>(t.size()));
        int w{}; pango_layout_get_pixel_size(label.layout.get(),&w,nullptr); return w;
    };
    const int brand=text_width("Rift")+14, summary=text_width(windows)+14;
    const bool show_brand=strip+brand<=area.width;
    const bool show_summary=show_brand && strip+brand+summary<=area.width;
    const int extra=area.width-strip-(show_brand?brand:0)-(show_summary?summary:0);
    int x=area.x+(p.align==Align::End?extra:p.align==Align::Center?extra/2:0);
    if(show_brand) {
        label.label("Rift",{x,0,brand-14,area.height},style.foreground); x+=brand;
    }
    const int first=std::clamp(active-n/2,0,count-n);
    const bool cycle=n<=2 && n<count;
    const auto accent=p.desk_accent.value_or(style.border_active);
    for(int j=0;j<n;++j,x+=cell+gap) {
        const int id=cycle?(active+j)%count:first+j;
        const bool current=id==active;
        const Rect box{x,(area.height-h)/2,cell,h};
        const auto population=state.mapped[id];
        const auto ink=current?(style.background|255u):subdued(style.foreground,population?96:62);
        draw::box(cr,box,p.desk_radius,current?accent:subdued(population?accent:style.foreground,population?24:7));
        const int marks=p.desk_marks?static_cast<int>(std::min<std::size_t>(population,3)):0;
        const bool advance=n==1;
        label.label(std::to_string(id+1),{x,box.y,cell-(advance?4:0),h-(marks?3:0)},ink,Align::Center);
        if(advance) {
            const int cx=x+cell-3,cy=box.y+h/2;
            draw::color(cr,ink); cairo_set_line_width(cr,1.3);
            cairo_move_to(cr,cx-1,cy-2); cairo_line_to(cr,cx+1,cy); cairo_line_to(cr,cx-1,cy+2); cairo_stroke(cr);
        }
        for(int m=0;m<marks;++m)
            draw::box(cr,{x+(cell-(marks*3-1))/2+m*3,box.y+h-4,2,2},1,ink);
        // Keep cell gaps and the reserved edges inert.
        targets.desks[n==1?(id+1)%count:id]=box;
    }
    if(show_summary) label.label(windows,{x-gap+14,0,summary-14,area.height},subdued(style.foreground,72));
}

}
Panel render(int width, int height, const Style& style, const DeskState& state, const std::vector<Widget>& widgets, PanelTargets* targets) {
    if (state.active >= workspace_count) throw std::invalid_argument("invalid active workspace");
    if (width <= 0 || width > max_width || height < 1 || height > max_height)
        throw std::invalid_argument("invalid panel dimensions");
    draw::Canvas canvas(width,height);
    auto* cr = canvas.cr.get();
    draw::box(cr,{0,0,width,height},style.panel.radius,style.background);
    draw::path(cr,{0,0,width,height},style.panel.radius);
    cairo_clip(cr);
    const auto pad = std::clamp(style.panel.padding,0,std::max(0,(width-20)/2));
    draw::Text label(cr,style.panel.font,style.panel.font_size);
    int end = width-pad;
    const int size = std::clamp(height-4,1,18);
    struct Slot { const Widget* widget; bool vector; int icon, text, width; };
    std::vector<Slot> slots;
    int total = 0;
    const int inner=width-2*pad;
    const int budget=std::max(0,std::min(inner*2/3,inner-28));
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
    PanelTargets layout;
    layout.status_left=slots.empty()?width:std::max(0,x-6);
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
    desk_strip(cr,label,{pad,0,end-pad,height},style,state,layout);
    if(targets) *targets=layout;
    return canvas.finish();
}
}
