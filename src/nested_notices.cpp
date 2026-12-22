#include "nested_session.hpp"
#include "eidos_draw.hpp"
#include <linux/input-event-codes.h>

namespace rift::nested {
void Session::paint_tray_menu() {
    const auto& menu=tray.menu();
    int w{},h{}; rift_output_size(&graphics,&w,&h);
    const int edge=graphics.panel?graphics.panel_h:0;
    const int pad=std::clamp(style.panel.padding,4,16);
    const int row=std::clamp(style.panel.font_size+12,22,58);
    const int width=std::min(w,std::clamp(style.notifications.width,120,360));
    const auto& m=style.tray_menu;
    int count=0, content=0;
    for(const auto& item:menu) {
        const int size=item.separator?m.separator_height:row;
        if(content+size>h-edge-2*pad)break;
        content+=size;++count;
    }
    if(width<=0 || count<=0)return;
    const int height=content+2*pad, x=std::clamp(tray_menu_x-width/2,0,w-width);
    const int y=style.edge==PanelEdge::Top?edge:h-edge-height;
    try {
        eidos::draw::Canvas canvas(width,height);
        auto* cr=canvas.cr.get();
        eidos::draw::frame(cr,{0,0,width,height},style.panel.radius,1,style.background,style.border_inactive);
        eidos::draw::Text label(cr,style.panel.font,style.panel.font_size);
        std::vector<std::pair<Rect,int32_t>> hits;
        int top=pad;
        auto hover=m.hover.value_or((style.border_active&0xffffff00u)|0x38u);
        auto separator=m.separator.value_or(style.border_inactive);
        auto disabled=m.disabled.value_or((style.foreground&0xffffff00u)|0x88u);
        for(int i=0;i<count;++i) {
            const auto& item=menu[i];
            if(item.separator) {
                const int line=std::min(m.separator_height,m.separator_width);
                if(line && width>2*pad)
                    eidos::draw::box(cr,{pad,top+(m.separator_height-line)/2,width-2*pad,line},0,separator);
                top+=m.separator_height;continue;
            }
            if(item.enabled && tray_menu_hover==item.id && width>2*m.inset)
                eidos::draw::box(cr,{m.inset,top,width-2*m.inset,row},m.row_radius,hover);
            label.label(item.label,{pad,top,width-2*pad,row},
                        item.enabled?style.foreground:disabled);
            if(item.enabled)hits.push_back({{x,y+top,width,row},item.id});
            top+=row;
        }
        auto px=canvas.finish();
        if(rift_output_toast(&graphics,px.argb.data(),width,height,x,y)){
            toast_hits.clear();tray_menu_hits=std::move(hits);tray_menu_box={x,y,width,height};toast_dirty=true;
        }
    } catch(const std::exception&){ }
}
bool Session::notice_hover(double x,double y) {
    if(tray.menu().empty())return false;
    const auto& box=tray_menu_box;
    const bool inside=box.width>0 && box.height>0 && x>=box.x && x<box.x+box.width &&
                       y>=box.y && y<box.y+box.height;
    std::optional<int32_t> next;
    if(inside) for(const auto& [r,id]:tray_menu_hits)
        if(x>=r.x && x<r.x+r.width && y>=r.y && y<r.y+r.height){next=id;break;}
    if(next!=tray_menu_hover) {
        tray_menu_hover=next;paint_tray_menu();
    }
    return inside;
}
void Session::sync_notices() {
    const auto now=Window::Clock::now();
    const auto& live=notices.list();
    // Bound retirement storage to previously visible cards. An unseen, expired or
    // evicted item never consumes another slot or delays a newly arrived notice.
    std::erase_if(toast_models,[&](auto& n){
        if(std::ranges::find(live,n.id,&eidos::Notice::id)!=live.end())return false;
        auto at=toast_periods.find(n.id);
        if(at!=toast_periods.end() && at->second.exit)return false;
        if(std::ranges::find(toast_ids,n.id)==toast_ids.end() || !style.notifications.exit.duration_ms ||
           !graphics.toast || !tray.menu().empty()){
            toast_periods.erase(n.id);return true;
        }
        toast_periods[n.id]={now,style.notifications.exit,true};
        return false;
    });
    for(const auto& n:live) {
        auto prev=std::ranges::find(toast_models,n.id,&eidos::Notice::id);
        if(prev==toast_models.end()) {
            toast_models.push_back(n);
            if(style.notifications.enter.duration_ms)
                toast_periods[n.id]={now,style.notifications.enter,false};
        } else *prev=n; // replacement retains its place and does not replay entry.
    }
    toast_dirty=true;paint_notices();desktop_bus.arm();
}

bool Session::tick_notices(Window::Clock::time_point now) {
    if(!toast_animating || !graphics.toast || !tray.menu().empty())return false;
    // At most five source slices of one cached texture. No layout, Lua, text
    // shaping, icon decoding or texture allocation while sampling a transition.
    const auto before=toast_models.size();
    std::erase_if(toast_models,[&](const auto& n) {
        auto it=toast_periods.find(n.id);
        if(it==toast_periods.end() || !it->second.exit)return false;
        if(now-it->second.start<std::chrono::milliseconds(it->second.spec.duration_ms))return false;
        toast_periods.erase(it);return true;
    });
    if(before!=toast_models.size()) {
        toast_dirty=true;paint_notices();return toast_animating;
    }
    std::array<rift_toast_part,RIFT_TOAST_PARTS> parts{};
    bool again=false;
    for(std::size_t k=0;k<toast_ids.size();++k) {
        const auto& r=toast_cards[k];
        auto& p=parts[k];
        p={r.x-graphics.toast_x,r.y-graphics.toast_y,r.width,r.height,r.x,r.y,toast_radii[k],1.f};
        auto it=toast_periods.find(toast_ids[k]);
        if(it==toast_periods.end())continue;
        const auto& a=it->second.spec;
        const double t=std::clamp(std::chrono::duration<double,std::milli>(now-it->second.start).count()/std::max(1,a.duration_ms),0.,1.);
        const auto eased=motion::curve(a.ease==eidos::Ease::Linear?motion::Ease::Linear:
            a.ease==eidos::Ease::OutCubic?motion::Ease::Out:motion::Ease::Smooth,t);
        const double offset=it->second.exit?eased:1-eased;
        p.x+=int(std::lround(offset*a.offset_x));p.y+=int(std::lround(offset*a.offset_y));
        p.alpha=static_cast<float>(std::lerp(a.alpha_from,a.alpha_to,eased));
        if(t<1)again=true;
        else {p.alpha=1;toast_periods.erase(it);}
    }
    // Hidden cards do not keep the output awake, including items queued behind
    // the visible stack. Discard invisible retirements immediately.
    bool removed=false;
    for(auto it=toast_periods.begin();it!=toast_periods.end();) {
        if(std::ranges::find(toast_ids,it->first)==toast_ids.end()) {
            if(it->second.exit){
                auto id=it->first;
                std::erase_if(toast_models,[id](auto& n){return n.id==id;});
                removed=true;
            }
            it=toast_periods.erase(it);
        } else ++it;
    }
    if(removed){toast_dirty=true;paint_notices();return toast_animating;}
    rift_output_toast_parts(&graphics,parts.data(),static_cast<unsigned>(toast_ids.size()));
    toast_animating=again;return again;
}

void Session::paint_notices() {
    if(shutting_down || !graphics.output || !graphics.viewport)return;
    const auto& t=style.notifications;
    notices.set_defaults(t.low_ms,t.normal_ms,t.critical_ms);
    if(!tray.menu().empty()){toast_animating=false;paint_tray_menu();return;}
    tray_menu_hits.clear();tray_menu_box={};tray_menu_hover.reset();
    int w{},h{}; rift_output_size(&graphics,&w,&h);
    const int panel=graphics.panel?graphics.panel_h:0;
    if(!toast_dirty && graphics.toast && w==toast_w && h==toast_h && panel==toast_panel)return;
    try {
        auto next=eidos::render_notices(w,h,panel,style,toast_models);
        if(!next) {
            if(graphics.toast)rift_output_toast(&graphics,nullptr,0,0,0,0);
            toast_hits.clear();toast_cards.clear();toast_ids.clear();toast_radii.clear();
            std::erase_if(toast_models,[&](auto& n){
                auto it=toast_periods.find(n.id);return it!=toast_periods.end() && it->second.exit;
            });
            toast_periods.clear();toast_animating=false;toast_dirty=false;return;
        }
        const auto& r=next->box;
        if(next->cards.size()>RIFT_TOAST_PARTS || next->cards.size()!=next->ids.size() ||
           next->radii.size()!=next->ids.size() ||
           !rift_output_toast(&graphics,next->pixels.argb.data(),r.width,r.height,r.x,r.y))return;
        toast_hits=std::move(next->hits);toast_cards=std::move(next->cards);
        toast_radii=std::move(next->radii);toast_ids=std::move(next->ids);
        toast_dirty=false;toast_w=w;toast_h=h;toast_panel=panel;
        toast_animating=true;tick_notices(Window::Clock::now());
    } catch(const std::exception&){ /* retain previous pixels and hit map on failed layout/upload */ }
}

bool Session::notice_press(double x,double y,uint32_t b) {
    if(!tray.menu().empty()) {
        if(b==BTN_LEFT)for(const auto& [r,id]:tray_menu_hits) {
            if(x>=r.x && x<r.x+r.width && y>=r.y && y<r.y+r.height) {
                const auto chosen=id;tray.choose(chosen);desktop_bus.arm();return true;
            }
        }
        tray.close_menu();return true;
    }
    tray.close_menu();
    const int part=rift_toast_at(&graphics,x,y);
    if(part<0 || static_cast<std::size_t>(part)>=toast_ids.size())return false;
    const auto id=toast_ids[part];
    if(std::ranges::find(notices.list(),id,&eidos::Notice::id)==notices.list().end())return true;
    x-=graphics.toast_parts[part].x-toast_cards[part].x;
    y-=graphics.toast_parts[part].y-toast_cards[part].y;
    for(const auto& hit:toast_hits) {
        if(hit.id!=id)continue;
        const auto& r=hit.area;
        if(x<r.x || x>=r.x+r.width || y<r.y || y>=r.y+r.height)continue;
        if(b==BTN_LEFT || b==BTN_RIGHT) {
            // Callback can synchronously replace the hit map.
            const auto id=hit.id;const std::string action=b==BTN_RIGHT?"":hit.action;
            notices.click(id,action);desktop_bus.arm();
        }
        return true;
    }
    return false;
}
}
