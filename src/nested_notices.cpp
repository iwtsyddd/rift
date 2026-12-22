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
    const int count=std::min<int>(menu.size(),(h-edge-2*pad)/row);
    if(width<=0 || count<=0)return;
    const int height=count*row+2*pad, x=std::clamp(tray_menu_x-width/2,0,w-width);
    const int y=style.edge==PanelEdge::Top?edge:h-edge-height;
    try {
        eidos::draw::Canvas canvas(width,height);
        auto* cr=canvas.cr.get();
        eidos::draw::frame(cr,{0,0,width,height},style.panel.radius,1,style.background,style.border_inactive);
        eidos::draw::Text label(cr,style.panel.font,style.panel.font_size);
        std::vector<std::pair<Rect,int32_t>> hits;
        for(int i=0;i<count;++i) {
            const auto& item=menu[i];
            const int top=pad+i*row;
            label.label(item.label,{pad,top,width-2*pad,row},
                        item.enabled?style.foreground:style.border_inactive);
            if(item.enabled)hits.push_back({{x,y+top,width,row},item.id});
        }
        auto px=canvas.finish();
        if(rift_output_toast(&graphics,px.argb.data(),width,height,x,y)){
            toast_hits.clear();tray_menu_hits=std::move(hits);toast_dirty=true;
        }
    } catch(const std::exception&){ }
}
void Session::paint_notices() {
    if(shutting_down || !graphics.output || !graphics.viewport)return;
    if(!tray.menu().empty()){paint_tray_menu();return;}
    tray_menu_hits.clear();
    const auto& list=notices.list();
    int w{},h{}; rift_output_size(&graphics,&w,&h);
    if(list.empty() || w<60 || h<48) {
        if(graphics.toast) rift_output_toast(&graphics,nullptr,0,0,0,0);
        toast_hits.clear(); return;
    }
    const auto& t=style.notifications;
    const int margin=std::min({t.margin,w/6,h/6});
    const int width=std::min(t.width,w-2*margin);
    const int used=graphics.panel?graphics.panel_h:0;
    const int space=h-used-2*margin;
    const int line=std::clamp(style.panel.font_size+7,17,46);
    const int pad=std::clamp(style.panel.padding,4,16);
    struct Row { const eidos::Notice* n; int height; bool actions; };
    std::vector<Row> rows;
    int height=0;
    for(auto i=list.rbegin();i!=list.rend() && int(rows.size())<t.visible;++i) {
        const bool actions=std::any_of(i->actions.begin(),i->actions.end(),[](auto& a){return a.first!="default";});
        const int row=2*pad+line+(!i->body.empty()?line:0)+(actions?line:0);
        if(height+row>space)break;
        rows.push_back({&*i,row,actions});height+=row;
    }
    if(!height){
        if(graphics.toast)rift_output_toast(&graphics,nullptr,0,0,0,0);
        toast_hits.clear();return;
    }
    const int x=t.anchor==eidos::Align::Start?margin:t.anchor==eidos::Align::Center?(w-width)/2:w-width-margin;
    const int y=style.edge==PanelEdge::Top?used+margin:h-used-margin-height;
    if(!toast_dirty && graphics.toast && graphics.toast_x==x && graphics.toast_y==y &&
       graphics.toast_h==height && graphics.toast_w==width)return;
    try {
        eidos::draw::Canvas canvas(width,height);
        auto* cr=canvas.cr.get();
        eidos::draw::Text label(cr,style.panel.font,style.panel.font_size);
        const auto bg=t.background.value_or(style.background), fg=t.foreground.value_or(style.foreground);
        std::vector<ToastHit> hits;
        int top=0;
        for(auto row:rows) {
            const auto& n=*row.n;
            eidos::draw::frame(cr,{0,top,width,row.height},style.panel.radius,1,bg,style.border_inactive);
            const auto& summary=n.summary.empty()?n.app:n.summary;
            label.label(summary,{pad,top+pad,width-line-2*pad,line},fg);
            label.label("×",{width-line-pad,top+pad,line,line},fg,eidos::Align::Center);
            hits.push_back({{x+width-line-pad,y+top+pad,line,line},n.id,{}});
            int cursor=top+pad+line;
            if(!n.body.empty()){
                label.label(n.body,{pad,cursor,width-pad*2,line},fg);
                cursor+=line;
            }
            if(row.actions) {
                int count=int(std::count_if(n.actions.begin(),n.actions.end(),[](auto& a){return a.first!="default";}));
                int pos=pad, cell=(width-2*pad)/count;
                for(const auto& [key,name]:n.actions)if(key!="default"){
                    label.label(name,{pos,cursor,cell-2,line},style.border_active);
                    hits.push_back({{x+pos,y+cursor,cell,line},n.id,key});pos+=cell;
                }
            }
            const auto def=std::find_if(n.actions.begin(),n.actions.end(),[](auto& a){return a.first=="default";});
            hits.push_back({{x,y+top,width,row.height},n.id,def==n.actions.end()?"":"default"});
            top+=row.height;
        }
        auto pixels=canvas.finish();
        if(rift_output_toast(&graphics,pixels.argb.data(),width,height,x,y)){
            toast_hits=std::move(hits);toast_dirty=false;
        }
    } catch(const std::exception&){ /* retain old pixels and corresponding hit map */ }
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
    if(!graphics.toast)return false;
    for(const auto& hit:toast_hits) {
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
