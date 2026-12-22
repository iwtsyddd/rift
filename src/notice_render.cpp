#include "notice_render.hpp"
#include "eidos_draw.hpp"
#include <algorithm>
#include <limits>
#include <utility>

namespace rift::eidos {
namespace {
using Layout = std::unique_ptr<PangoLayout,decltype(&g_object_unref)>;
struct TextBlock {
    Layout layout{nullptr,g_object_unref};
    int height{};
    std::uint32_t color{};
};
PangoAlignment alignment(Align a) {
    return a==Align::Start?PANGO_ALIGN_LEFT:a==Align::End?PANGO_ALIGN_RIGHT:PANGO_ALIGN_CENTER;
}
TextBlock text(cairo_t* cr, std::string_view value, const ToastTextStyle& style,
               int width, int lines=1) {
    TextBlock out;
    if(value.empty()||width<=0||lines<=0)return out;
    // All lengths are bounded before Pango shape; text is plaintext, never markup.
    out.layout.reset(pango_cairo_create_layout(cr));
    if(!out.layout)return out;
    auto* layout=out.layout.get();
    auto font=std::unique_ptr<PangoFontDescription,decltype(&pango_font_description_free)>(
        pango_font_description_from_string(style.font.c_str()),pango_font_description_free);
    if(!font)return {};
    pango_font_description_set_absolute_size(font.get(),std::clamp(style.font_size,7,64)*PANGO_SCALE);
    pango_layout_set_font_description(layout,font.get());
    // Negative line count is per paragraph; a positive pixel height caps
    // total lines including explicit newlines in messages.
    pango_layout_set_text(layout,"Mg",2);
    int line_height{};
    pango_layout_get_pixel_size(layout,nullptr,&line_height);
    const int height_cap=std::max(1,line_height)*std::clamp(lines,1,16);
    pango_layout_set_width(layout,width*PANGO_SCALE);
    pango_layout_set_height(layout,height_cap*PANGO_SCALE);
    pango_layout_set_single_paragraph_mode(layout,lines==1);
    pango_layout_set_wrap(layout,PANGO_WRAP_WORD_CHAR);
    pango_layout_set_ellipsize(layout,PANGO_ELLIPSIZE_END);
    pango_layout_set_alignment(layout,alignment(style.align));
    pango_layout_set_text(layout,value.data(),static_cast<int>(std::min<std::size_t>(value.size(),16384)));
    pango_layout_get_pixel_size(layout,nullptr,&out.height);
    out.height=std::min(out.height,height_cap);
    out.color=style.color;
    return out;
}
void paint(cairo_t* cr,const TextBlock& block,Rect area) {
    if(!block.layout||area.width<=0||area.height<=0)return;
    cairo_save(cr);
    cairo_rectangle(cr,area.x,area.y,area.width,area.height);cairo_clip(cr);
    cairo_move_to(cr,area.x,area.y+std::max(0,(area.height-block.height)/2));
    draw::color(cr,block.color);pango_cairo_show_layout(cr,block.layout.get());
    cairo_restore(cr);
}
struct Action {
    std::string key;
    TextBlock label;
    Rect area;
};
struct Row {
    const Notice* notice{};
    ToastVisual style;
    int height{}, text_x{}, text_width{}, content_y{}, content_height{}, text_gap{};
    Rect image{}, close{};
    TextBlock app,title,body,close_label,fallback;
    std::vector<Action> actions;
};
Row measure(cairo_t* cr,int width,const Notice& n,ToastVisual style) {
    Row row;
    row.notice=&n;row.style=std::move(style);
    auto& t=row.style;
    const int padding=std::clamp(t.padding,0,std::max(0,(width-48)/2));
    t.border_width=std::clamp(t.border_width,0,std::min(16,(width-48)/2));
    t.accent_width=std::clamp(t.accent_width,0,std::max(0,std::min(24,width/8)));
    const int left=padding+t.border_width+(t.accent_side==Align::Start?t.accent_width:0);
    const int right=width-padding-t.border_width-(t.accent_side==Align::End?t.accent_width:0);
    if(right-left<18)return row;
    row.content_y=padding+t.border_width;
    row.text_gap=std::clamp(padding/3,1,5);
    row.text_x=left;row.text_width=right-left;
    // Close control and icon have dedicated non-overlapping slots.
    if(t.show_close&&!t.close_glyph.empty()&&row.text_width>=48){
        int size=std::clamp(t.title.font_size+7,17,64);
        size=std::min(size,row.text_width-24);
        row.close={right-size,row.content_y,size,size};
        row.text_width-=size+row.text_gap;
        ToastTextStyle close_style=t.title;
        close_style.color=t.close_color;close_style.align=Align::Center;
        row.close_label=text(cr,t.close_glyph,close_style,size);
    }
    const bool icon=t.show_icon&&(n.image||t.icon_fallback);
    if(icon&&row.text_width>=48) {
        const int size=std::clamp(t.icon_size,8,std::min(96,row.text_width-32));
        const int gap=std::clamp(padding/2,4,12);
        if(row.text_width-size-gap>=24) {
            if(t.icon_side==Align::End)row.image={row.text_x+row.text_width-size,row.content_y,size,size};
            else {row.image={row.text_x,row.content_y,size,size};row.text_x+=size+gap;}
            row.text_width-=size+gap;
            if(!n.image&&t.icon_fallback){
                // First full UTF-8 character is a deterministic application glyph.
                std::string_view initial=n.app.empty()?std::string_view("•"):std::string_view(n.app);
                const auto ch=g_utf8_get_char_validated(initial.data(),static_cast<gssize>(initial.size()));
                if(ch==static_cast<gunichar>(-1)||ch==static_cast<gunichar>(-2)||g_unichar_iscntrl(ch)||g_unichar_isspace(ch))
                    initial="•";
                else initial=initial.substr(0,static_cast<std::size_t>(g_utf8_next_char(initial.data())-initial.data()));
                ToastTextStyle fallback=t.title;
                fallback.font_size=std::max(8,size*2/3);
                fallback.align=Align::Center;
                row.fallback=text(cr,initial,fallback,size);
            }
        }
    }
    if(t.show_app&&!n.app.empty()&&!n.summary.empty())row.app=text(cr,n.app,t.app,row.text_width);
    row.title=text(cr,n.summary.empty()?n.app:n.summary,t.title,row.text_width);
    if(!n.body.empty())row.body=text(cr,n.body,t.body,row.text_width,t.body_lines);
    int text_height=0;
    for(const auto* b:{&row.app,&row.title,&row.body})if(b->height){
        if(text_height)text_height+=row.text_gap;
        text_height+=b->height;
    }
    row.content_height=std::max({text_height,row.image.height,row.close.height,16});
    int cursor=row.content_y+row.content_height;
    // Equal-width cells, with bounded number and width; a hidden action is
    // never left in the hit map. "default" is the card action, not a button.
    const int gap=std::clamp(t.actions.gap,0,24);
    std::vector<const std::pair<std::string,std::string>*> actions;
    const int max_cells=std::clamp((right-left+gap)/(36+gap),0,8);
    for(const auto& a:n.actions)if(a.first!="default"&&!a.first.empty()&&!a.second.empty()&&
                                  static_cast<int>(actions.size())<max_cells)actions.push_back(&a);
    if(!actions.empty()){
        const int count=static_cast<int>(actions.size());
        const int full=right-left-gap*(count-1);
        const int cell=full/count;
        const int height=std::clamp(t.actions.height,12,80);
        cursor+=std::clamp(padding/2,4,12);
        ToastTextStyle label_style{t.actions.font,t.actions.font_size,t.actions.color,t.actions.align};
        int x=left;
        for(int i=0;i<count;++i){
            const int cw=cell+(i==count-1?full-cell*count:0);
            const auto& a=*actions[i];
            row.actions.push_back({a.first,text(cr,a.second,label_style,cw-8),{x,cursor,cw,height}});
            x+=cw+gap;
        }
        cursor+=height;
    }
    row.height=cursor+padding+t.border_width;
    return row;
}
void image(cairo_t* cr,const Row& row,Rect box) {
    const auto& source=row.notice->image;
    if(!source){
        paint(cr,row.fallback,box);
        return;
    }
    if(cairo_surface_status(source.get())!=CAIRO_STATUS_SUCCESS||
       cairo_surface_get_type(source.get())!=CAIRO_SURFACE_TYPE_IMAGE)return;
    const int w=cairo_image_surface_get_width(source.get()),h=cairo_image_surface_get_height(source.get());
    if(w<=0||h<=0)return;
    cairo_save(cr);
    cairo_rectangle(cr,box.x,box.y,box.width,box.height);cairo_clip(cr);
    const double scale=double(box.width)/std::max(w,h);
    cairo_translate(cr,box.x+(box.width-w*scale)/2,box.y+(box.height-h*scale)/2);
    cairo_scale(cr,scale,scale);
    cairo_set_source_surface(cr,source.get(),0,0);cairo_paint(cr);
    cairo_restore(cr);
}
}
std::optional<NoticeStack> render_notices(int screen_w,int screen_h,int panel_height,
                                         const Style& style,const std::vector<Notice>& notices) {
    if(notices.empty()||screen_w<60||screen_h<48||
       screen_w>max_width||screen_h>max_width)return {};
    const auto& t=style.notifications;
    const int margin=std::clamp(t.margin,0,std::min(screen_w/6,screen_h/6));
    const int width=std::clamp(t.width,1,std::min(screen_w-2*margin,2048));
    if(width<60)return {};
    const bool bottom=t.edge==ToastEdge::Bottom||(t.edge==ToastEdge::Panel&&style.edge==PanelEdge::Bottom);
    const bool same_edge=bottom?style.edge==PanelEdge::Bottom:style.edge==PanelEdge::Top;
    const int panel= same_edge?std::clamp(panel_height,0,screen_h):0;
    // Even malformed direct callers cannot allocate an enormous surface.
    const int space=std::min(screen_h-panel-2*margin,4096);
    if(space<24)return {};
    const int gap=std::clamp(t.gap,0,64), count=std::clamp(t.visible,1,16);
    draw::Canvas measure_canvas(1,1);
    std::vector<Row> rows;
    int height=0;
    for(std::size_t i=0;i<notices.size()&&static_cast<int>(rows.size())<count;++i){
        const auto& n=notices[t.newest_first?notices.size()-1-i:i];
        auto row=measure(measure_canvas.cr.get(),width,n,style.toast_visual(n.urgency));
        if(row.height<=0||height+row.height+(rows.empty()?0:gap)>space)break;
        height+=row.height+(rows.empty()?0:gap);
        rows.push_back(std::move(row));
    }
    if(rows.empty())return {};
    const int x=t.anchor==Align::Start?margin:t.anchor==Align::Center?(screen_w-width)/2:screen_w-width-margin;
    const int y=bottom?screen_h-panel-margin-height:panel+margin;
    draw::Canvas canvas(width,height);
    auto* cr=canvas.cr.get();
    NoticeStack result;result.box={x,y,width,height};
    int top=bottom?height:0;
    for(auto& row:rows) {
        if(bottom)top-=row.height;
        const auto& n=*row.notice;
        const auto& v=row.style;
        const Rect card{0,top,width,row.height};
        const int radius=std::clamp(v.radius,0,std::min(width,row.height)/2);
        const int border=std::clamp(v.border_width,0,std::max(0,(std::min(width,row.height)-2)/2));
        draw::frame(cr,card,radius,border,v.background,v.border);
        if(!v.layers.empty()){
            Rect inside{border,top+border,width-2*border,row.height-2*border};
            if(inside.width>0&&inside.height>0){
                cairo_save(cr);draw::path(cr,inside,std::max(0,radius-border));cairo_clip(cr);
                const auto aligned=[](int origin,int available,int extent,Align align){
                    const int extra=available-extent;
                    return origin+(align==Align::Start?0:align==Align::End?extra:extra/2);
                };
                for(std::size_t i=0;i<std::min<std::size_t>(v.layers.size(),8);++i){
                    const auto& layer=v.layers[i];
                    if(!(layer.fill&255))continue;
                    const int lw=layer.width?std::clamp(layer.width,1,4096):inside.width;
                    const int lh=layer.height?std::clamp(layer.height,1,4096):inside.height;
                    const int lx=aligned(inside.x,inside.width,lw,layer.align)+std::clamp(layer.x,-4096,4096);
                    const int ly=aligned(inside.y,inside.height,lh,layer.valign)+std::clamp(layer.y,-4096,4096);
                    draw::box(cr,{lx,ly,lw,lh},std::clamp(layer.radius,0,std::min(lw,lh)/2),layer.fill);
                }
                cairo_restore(cr);
            }
        }
        if(v.accent_width>0&&(v.accent&255)){
            // Clip the accent against the inner rounded card to preserve its outline.
            Rect inside{border,top+border,width-2*border,row.height-2*border};
            if(inside.width>0&&inside.height>0){
                cairo_save(cr);draw::path(cr,inside,std::max(0,radius-border));cairo_clip(cr);
                const int aw=std::min(v.accent_width,inside.width);
                draw::box(cr,{v.accent_side==Align::End?inside.x+inside.width-aw:inside.x,inside.y,aw,inside.height},0,v.accent);
                cairo_restore(cr);
            }
        }
        auto local=[&](Rect area){area.y+=top;return area;};
        auto absolute=[&](Rect area){area.x+=x;area.y+=y+top;return area;};
        if(row.image.width)image(cr,row,local(row.image));
        if(row.close.width){
            paint(cr,row.close_label,local(row.close));
            result.hits.push_back({absolute(row.close),n.id,{}});
        }
        int cursor=row.content_y;
        for(const auto* block:{&row.app,&row.title,&row.body})if(block->height){
            paint(cr,*block,local({row.text_x,cursor,row.text_width,block->height}));
            cursor+=block->height+row.text_gap;
        }
        for(const auto& action:row.actions){
            const auto area=local(action.area);
            if(v.actions.background&255)draw::box(cr,area,std::clamp(v.actions.radius,0,std::min(area.width,area.height)/2),v.actions.background);
            paint(cr,action.label,{area.x+4,area.y,area.width-8,area.height});
            result.hits.push_back({absolute(action.area),n.id,action.key});
        }
        result.cards.push_back({x,y+top,width,row.height});
        result.ids.push_back(n.id);result.radii.push_back(radius);
        const bool def=std::ranges::any_of(n.actions,[](const auto& a){return a.first=="default";});
        result.hits.push_back({result.cards.back(),n.id,def?"default":""});
        if(bottom)top-=gap;else top+=row.height+gap;
    }
    result.pixels=canvas.finish();
    return result;
}
}
