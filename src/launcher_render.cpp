#include "launcher.hpp"
#include "eidos_draw.hpp"
#include <initializer_list>

namespace rift::eidos {
namespace {
constexpr int min_w = 160, min_h = 100;
}
std::optional<Rect> launcher_box(Size output, PanelReserve reserve, const Style& style) {
    if (output.width < 180 || output.height < 110) return std::nullopt;
    const auto reserved = std::clamp(reserve.height,0,output.height);
    const int body_h = output.height-reserved;
    if (body_h < 110) return std::nullopt;
    const auto& s = style.launcher;
    const auto mx = std::clamp(s.margin,0,(output.width-min_w)/2);
    const auto my = std::clamp(s.margin,0,(body_h-min_h)/2);
    const auto w = std::clamp(s.width,min_w,std::min(max_width,output.width-2*mx));
    const auto h = std::clamp(s.height,min_h,std::min(max_width,body_h-2*my));
    const auto free = body_h-h;
    const auto top = reserve.edge == PanelEdge::Top ? reserved : 0;
    const auto y = s.anchor == Align::Start ? my : s.anchor == Align::End ? free-my : free/2;
    return Rect{(output.width-w)/2,top+y,w,h};
}
Panel render_launcher(int width, int height, const Style& style, Launcher& list, bool failed) {
    if (width < min_w || height < min_h || width > max_width || height > max_width)
        throw std::invalid_argument("invalid launcher dimensions");
    const auto& s = style.launcher;
    draw::Canvas canvas(width,height);
    auto* cr = canvas.cr.get();
    const Rect outer{0,0,width,height};
    const int border = std::clamp(s.border_width,0,(height-78)/2);
    draw::frame(cr,outer,std::min(s.radius,std::min(width,height)/2),border,
                s.background.value_or(style.background),s.border);
    draw::path(cr,outer,s.radius);
    cairo_clip(cr);

    const int padx = std::clamp(s.padding,border,(width-48)/2);
    const int pady = std::clamp(s.padding,border,(height-78)/2);
    const int inset = std::clamp(s.text_padding,0,(width-2*padx-24)/2);
    const int inner_h = height-2*pady;
    const int gap = std::clamp(s.gap,0,(inner_h-74)/2);
    const int footer_h = std::clamp(s.row_height,18,std::max(18,(inner_h-2*gap)/3));
    const int footer_y = height-pady-footer_h;
    const int input_h = std::clamp(s.input_height,18,inner_h-2*gap-footer_h-18);
    const int rows_y = pady+input_h+gap;
    const int rows_h = footer_y-gap-rows_y;
    const int row = std::clamp(s.row_height,18,rows_h);
    const int steps = row+s.row_gap;
    const auto rows = static_cast<std::size_t>((rows_h+s.row_gap)/steps);
    const auto selected=list.selected;
    const auto& query=list.query;
    const auto offset = list.viewport(rows);
    const int inner_w = width-2*padx, label_x = padx+inset, label_w = inner_w-2*inset;
    const auto fg = s.foreground.value_or(style.foreground);
    draw::Text text(cr,s.font);
    draw::box(cr,{padx,pady,inner_w,input_h},s.item_radius,s.input);
    // Choose complete hints by their shaped width, not a hard-coded window
    // breakpoint: a user font or a wide preset can change what actually fits.
    auto fitting=[&](std::initializer_list<std::string_view> hints) {
        for (auto hint:hints) if (text.fits(hint,label_w)) return hint;
        return *(hints.end()-1);
    };
    if (query.empty()) {
        auto hint=fitting({
            "Search apps"
#ifdef RIFT_ENABLE_CALCULATOR
            "   ·   = calculate"
#endif
#ifdef RIFT_ENABLE_EMOJI
            "   ·   : emoji"
#endif
            , "Search"
#ifdef RIFT_ENABLE_CALCULATOR
            "  ·  = calc"
#endif
#ifdef RIFT_ENABLE_EMOJI
            "  ·  : emoji"
#endif
            , "Search"});
        text.label(hint,{label_x,pady,label_w,input_h},s.placeholder);
    } else {
        // Input is append-only. Preserve the editable end of long expressions
        // and searches; result titles continue to ellipsize at the other end.
        text.label(query,{label_x,pady,label_w,input_h},s.input_text,Align::Start,PANGO_ELLIPSIZE_START);
    }
    if (!list.count()) {
        auto hint=list.empty_hint();
        if (list.mode()==SearchMode::apps) hint=fitting({hint,"No matching apps","No matches"});
        text.label(hint,{label_x,rows_y,label_w,row},fg);
    }
    for (auto i = offset; i < list.count() && i-offset < rows; ++i) {
        const int y = rows_y+steps*static_cast<int>(i-offset);
        if (i==selected) draw::box(cr,{padx,y,inner_w,row},s.item_radius,s.selected_bg);
        const int size=std::min(row-4,24);
        const bool app_icons=s.show_icons && list.mode()==SearchMode::apps;
        const int shift=app_icons ? size+6 : 0;
        if (app_icons) {
            if (auto* icon=list.icon(i)) {
                cairo_save(cr); cairo_translate(cr,label_x,y+(row-size)/2);
                cairo_scale(cr,double(size)/32,double(size)/32);
                cairo_set_source_surface(cr,icon,0,0); cairo_paint(cr); cairo_restore(cr);
            } else {
                const int cell=std::max(2,size/4), x=label_x+(size-2*cell-2)/2, t=y+(row-2*cell-2)/2;
                for (int dy:{0,cell+2}) for (int dx:{0,cell+2})
                    draw::box(cr,{x+dx,t+dy,cell,cell},1,i==selected ? s.selected_text : fg);
            }
        }
        text.label(list.title(i),{label_x+shift,y,std::max(1,label_w-shift),row},i==selected ? s.selected_text : fg);
    }
    const bool copy=list.mode()!=SearchMode::apps;
    const auto footer=failed ? (copy ? fitting({"Could not copy to Rift clipboard","Copy failed"})
                                     : fitting({"Could not launch  ·  see Rift log","Launch failed"})) :
        !list.count() ? fitting({"Esc  Close","Esc"}) :
        (copy ? fitting({"Enter  Copy to Rift clipboard     Esc  Close","Enter Copy  ·  Esc Close","↵ Copy  ·  Esc","↵ Copy"})
              : fitting({"↑↓ Select    PgUp/PgDn Page    Enter Open    Esc Close",
                         "↑↓ Select    Enter Open    Esc Close","Enter Open  ·  Esc Close","↵ Open  ·  Esc","↵ Open"}));
    text.label(footer,
               {label_x,footer_y,label_w,footer_h},failed ? s.error : fg);
    return canvas.finish();
}
}
