#include "eidos_icons.hpp"

namespace rift::eidos {
std::string panel_title(std::string_view title) {
    // Limit expensive shaping; don't split multibyte characters at the cap.
    title = title.substr(0,512);
    std::string clean;
    bool space=false;
    while (!title.empty()) {
        const auto c=g_utf8_get_char_validated(title.data(),static_cast<gssize>(title.size()));
        if (c==static_cast<gunichar>(-2)) break;
        if (c==static_cast<gunichar>(-1)) { title.remove_prefix(1); continue; }
        const auto length=static_cast<std::size_t>(g_utf8_next_char(title.data())-title.data());
        if (g_unichar_isspace(c)) space=!clean.empty();
        else if (!g_unichar_iscntrl(c) && c!=0x061c && c!=0x200e && c!=0x200f &&
                 !(c>=0x202a && c<=0x202e) && !(c>=0x2066 && c<=0x2069)) {
            if (space) clean+=' ';
            space=false;
            clean.append(title.substr(0,length));
        }
        title.remove_prefix(length);
    }
    return clean;
}

namespace {
// Only the current desk and mapped desks participate in paint and hit-testing.
// At small widths keep a slice of the real IDs, always containing the current one.
void desk_strip(cairo_t* cr, draw::Text& label, Rect area, const Style& style,
               const DeskState& state, PanelTargets& targets) {
    const int h=std::min(32,area.height-4);
    if (h<8 || area.width<12) return;
    const auto& p=style.panel;
    std::array<std::size_t,workspace_count> visible{};
    int count=0,current=0;
    for(std::size_t id=0;id<workspace_count;++id) {
        if(id==state.active) current=count;
        else if(!state.mapped[id]) continue;
        visible[count++]=id;
    }
    const int digit_size=std::min({p.font_size,std::max(8,(area.height-3)*3/4),area.width-4});
    const int gap=2, ideal=std::clamp(digit_size+7,20,44);
    const int min_cell=std::clamp(digit_size+3,16,36);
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
    const int brand=p.focus_header ? 0 : text_width("Rift")+14;
    const int summary=p.focus_header ? 0 : text_width(windows)+14;
    const bool show_brand=!p.focus_header && strip+brand<=area.width;
    const bool show_summary=show_brand && strip+brand+summary<=area.width;
    const int extra=area.width-strip-(show_brand?brand:0)-(show_summary?summary:0);
    int x=area.x+(p.focus_header || p.align==Align::Center ? extra/2 : p.align==Align::End ? extra : 0);
    if(show_brand) {
        label.label("Rift",{x,0,brand-14,area.height},style.foreground); x+=brand;
    }
    const int first=std::clamp(current-n/2,0,count-n);
    const auto accent=p.desk_accent.value_or(style.foreground);
    const int mark_y=std::min(area.height-3,(area.height+digit_size)/2+1);
    std::optional<draw::Text> compact;
    auto& digit=digit_size==p.font_size?label:compact.emplace(cr,p.font,digit_size);
    for(int j=0;j<n;++j,x+=cell+gap) {
        const auto id=visible[first+j];
        const bool selected=id==state.active;
        const auto ink=selected?style.foreground:draw::subdued(style.foreground,82);
        digit.label(std::to_string(id+1),{x,0,cell,area.height},ink,Align::Center);
        if(selected) {
            draw::box(cr,{x+(cell-10)/2,mark_y,10,2},p.desk_radius,accent);
        } else if(p.desk_marks) {
            const int marks=static_cast<int>(std::min<std::size_t>(state.mapped[id],3));
            for(int m=0;m<marks;++m)
                draw::box(cr,{x+(cell-(marks*3-1))/2+m*3,mark_y,2,2},1,ink);
        }
        // The unpainted area around each number is still a full mouse target.
        // Cell gaps, hidden IDs and the reserved edges are inert.
        targets.desks[id]={x,(area.height-h)/2,cell,h};
    }
    if(show_summary) label.label(windows,{x-gap+14,0,summary-14,area.height},draw::subdued(style.foreground,72));
}

}
Panel render(int width, int height, const Style& style, const DeskState& state,
             const std::vector<Widget>& widgets, PanelTargets* targets, std::string_view keyboard_layout,
             std::string_view focused_title) {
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
    const int size = std::clamp(height-4,1,16);
    struct Slot { const Widget* widget; draw::Icon symbol; int icon, text, width; };
    struct Strip { std::vector<Slot> slots; int width{}; };
    const int inner=width-2*pad;
    const bool centered=std::any_of(widgets.begin(),widgets.end(),[](auto& w){return w.zone==WidgetZone::Center;});
    const int mid=width/2;
    const int budget=style.panel.focus_header
        ? std::max(0,std::min(inner/3,end-mid-18))
        : std::max(0,std::min(centered?inner/3:inner*2/3,inner-28));
    auto measure = [&](const std::string& value, int cap){
        if (value.empty()) return 0;
        label.size(label.font_size);
        pango_layout_set_width(label.layout.get(),-1);
        pango_layout_set_text(label.layout.get(),value.data(),static_cast<int>(value.size()));
        int measured{}; pango_layout_get_pixel_size(label.layout.get(),&measured,nullptr);
        return std::min(cap,measured);
    };
    auto pack=[&](WidgetZone zone,int room) {
      Strip strip;
      for (const auto& widget : widgets) {
        if (widget.zone!=zone) continue;
        const auto symbol = draw::icon_named(widget.icon);
        const int iw = (symbol!=draw::Icon::None || widget.image) ? size : measure(widget.icon,32);
        const int gap = iw && !widget.text.empty() ? 4 : 0;
        int available = room-strip.width-(strip.slots.empty()?0:8);
        if (available < iw+gap || available <= 0) break;
        const int tw = std::min(measure(widget.text,150),available-iw-gap);
        Slot slot{&widget,symbol,iw,tw,iw+gap+tw};
        if (!slot.width) continue;
        strip.width += (strip.slots.empty()?0:8) + slot.width;
        strip.slots.push_back(slot);
      }
      return strip;
    };
    auto right=pack(WidgetZone::Right,budget);
    int x=end-right.width;
    PanelTargets layout;
    layout.status_left=right.slots.empty()?width:std::max(0,x-6);
    // Put the passive layout label just left of the widgets. At narrow
    // widths it yields to the existing widget and desk budgets. The widgets
    // keep their previous quick-settings hit region and right alignment.
    int status_start = x;
    const int gap = right.slots.empty() ? 0 : 8;
    const int layout_size = std::min({style.panel.font_size,12,height-4});
    const int layout_width = std::max(size,2*layout_size);
    if (!keyboard_layout.empty() && layout_size>=8 && right.width+gap+layout_width<=budget) {
        draw::Text compact(cr,style.panel.font,layout_size);
        if (compact.fits(keyboard_layout,layout_width)) {
            status_start -= gap+layout_width;
            compact.label(keyboard_layout,{status_start,0,layout_width,height},style.foreground,Align::Center);
        }
    }
    if (status_start<end && status_start>=6) {
        const int rule = std::min(height-2,12);
        if (rule>0) draw::box(cr,{status_start-5,(height-rule)/2,1,rule},0,draw::subdued(style.foreground,24));
    }
    auto paint=[&](const Strip& strip,int at) {
      int x=at;
      for (const auto& slot : strip.slots) {
        const auto& item = *slot.widget;
        auto rgba = style.foreground;
        if (item.state != Signal::On) rgba=draw::subdued(rgba,item.state == Signal::Off ? 68 : 48);
        if (item.image) {
            cairo_save(cr); cairo_translate(cr,x,(height-size)/2);
            const int iw = cairo_image_surface_get_width(item.image.get()), ih = cairo_image_surface_get_height(item.image.get());
            if (iw > 0 && ih > 0) {
                cairo_scale(cr,double(size)/iw,double(size)/ih);
                cairo_set_source_surface(cr,item.image.get(),0,0);
                cairo_paint_with_alpha(cr,double(rgba&255)/255);
            }
            cairo_restore(cr);
        } else if (slot.symbol!=draw::Icon::None) draw::icon(cr,slot.symbol,x,(height-size)/2,size,item.state,rgba);
        else if (slot.icon) label.label(item.icon,{x,0,slot.icon,height},rgba);
        if (slot.text) label.label(item.text,{x+slot.width-slot.text,0,slot.text,height},rgba);
        x += slot.width + 8;
    }
    };
    paint(right,x);
    if (status_start<end) end=status_start-8;
    // Center is the physical panel center, not the midpoint of the
    // leftover space after an adapter changes width. Reserve room for
    // the current desktop even when the panel is very narrow.
    if (style.panel.focus_header) {
        const int half=std::max(0,std::min(mid-pad,end-mid));
        desk_strip(cr,label,{mid-half,0,2*half+(width%2 && mid+half<end),height},style,state,layout);
        int desk_left=mid, desk_right=mid;
        for (const auto& cell:layout.desks) if (cell.width) {
            desk_left=std::min(desk_left,cell.x);
            desk_right=std::max(desk_right,cell.x+cell.width);
        }
        const int left_end=desk_left-12, center_start=desk_right+12;
        auto left=pack(WidgetZone::Left,std::max(0,std::min(inner/3,left_end-pad-24)));
        const int left_start=left_end-left.width;
        if (left.width) {
            paint(left,left_start); layout.extra_widgets[0]={left_start,0,left.width,height};
        }
        auto center=pack(WidgetZone::Center,std::max(0,std::min(inner/4,end-center_start)));
        if (center.width) {
            paint(center,center_start); layout.extra_widgets[1]={center_start,0,center.width,height};
        }
        const int title_width=std::min(inner/4,(left.width?left_start-12:left_end)-pad);
        if (title_width>=24) {
            const auto title=panel_title(focused_title);
            label.label(title.empty()?std::string_view("Rift"):std::string_view(title),
                        {pad,0,title_width,height},style.foreground);
        }
        if (targets) *targets=layout;
        return canvas.finish();
    }
    auto center=pack(WidgetZone::Center,std::max(0,2*std::min({mid-pad-36,end-mid-8,inner/6})));
    if (center.width) {
        int start=mid-center.width/2;
        paint(center,start); layout.extra_widgets[1]={start,0,center.width,height};
        end=start-8;
    }
    auto left=pack(WidgetZone::Left,std::max(0,std::min(inner/3,end-pad-36)));
    int start=pad;
    if (left.width) {
        paint(left,start); layout.extra_widgets[0]={start,0,left.width,height}; start+=left.width+8;
    }
    desk_strip(cr,label,{start,0,end-start,height},style,state,layout);
    if(targets) *targets=layout;
    return canvas.finish();
}
}
