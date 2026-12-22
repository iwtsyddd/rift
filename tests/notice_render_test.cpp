#include "notice_render.hpp"
#include <cairo.h>
#include <cassert>
#include <algorithm>
#include <memory>
#include <vector>

using namespace rift;
using namespace rift::eidos;
static bool contains(Rect r,int x,int y) { return x>=r.x&&y>=r.y&&x<r.x+r.width&&y<r.y+r.height; }
static uint32_t pixel(const NoticeStack& stack,int x,int y) {
    assert(contains(stack.box,x,y));
    return stack.pixels.argb[std::size_t(y-stack.box.y)*stack.box.width+x-stack.box.x];
}
int main() {
    Style style;
    auto& t=style.notifications;
    t.width=260;t.margin=10;t.gap=7;t.visible=3;
    auto& a=t.appearance;
    a.padding=8;a.radius=12;a.border_width=0;a.body_lines=3;
    a.background=0x203040ff;a.show_app=true;
    a.icon_size=36;a.icon_side=Align::End;a.icon_fallback=true;
    a.accent_width=4;a.accent=0x0000ffff;
    a.actions.background=0x112233ff;
    t.critical.background=0x803020ff;
    Notice older,newer;
    older.id=1;older.app="Test";older.summary="Title";
    older.body="first\nsecond\nthird\nfourth\nfifth";
    older.actions={{"default","open"},{"a","one"},{"b","two"}};
    newer.id=2;newer.app="Other";newer.summary="Urgent";newer.urgency=2;
    newer.image=std::shared_ptr<cairo_surface_t>(cairo_image_surface_create(CAIRO_FORMAT_ARGB32,16,16),cairo_surface_destroy);
    auto* cr=cairo_create(newer.image.get());cairo_set_source_rgb(cr,1,0,0);cairo_paint(cr);cairo_destroy(cr);
    auto r=render_notices(800,600,28,style,{older,newer});
    assert(r&&r->box.x==530&&r->box.y==38&&r->box.width==260);
    assert(r->ids==std::vector<uint32_t>({2,1})&&r->cards.size()==2&&r->radii==std::vector<int>({12,12}));
    auto new_card=r->cards[0],old_card=r->cards[1];
    assert(old_card.y==new_card.y+new_card.height+7);
    int gx=r->box.x+r->box.width/2,gy=new_card.y+new_card.height+3;
    assert(pixel(*r,gx,gy)==0);
    for(const auto& hit:r->hits)assert(!contains(hit.area,gx,gy));
    // Urgency overrides paint only its own card.
    assert(pixel(*r,new_card.x+new_card.width/2,new_card.y+2)==0xff803020);
    assert(pixel(*r,old_card.x+old_card.width/2,old_card.y+2)==0xff203040);
    // App image is visible and region independent of text, fallback has no red pixels.
    int image_pixels=0;
    for(int y=new_card.y;y<new_card.y+new_card.height;++y)
        for(int x=new_card.x;x<new_card.x+new_card.width;++x)
             if(pixel(*r,x,y)==0xffff0000)++image_pixels;
    assert(image_pixels>100);
    auto no_image=newer;no_image.image.reset();
    auto fallback=render_notices(800,600,28,style,{no_image});assert(fallback);
    auto no_fallback=style;no_fallback.notifications.appearance.icon_fallback=false;
    auto bare=render_notices(800,600,28,no_fallback,{no_image});assert(bare);
    assert(fallback->pixels.argb!=bare->pixels.argb);
    auto short_text=older;short_text.body="first";
    auto longer=render_notices(800,600,28,style,{older});
    auto shorter=render_notices(800,600,28,style,{short_text});
    assert(longer&&shorter&&longer->box.height>shorter->box.height&&longer->box.height-shorter->box.height<80);
    // Card default action remains below the explicit actions in hit precedence.
    int action_count=0;bool default_found=false;
    for(auto& hit:r->hits)if(hit.id==1){
        if(hit.action=="default")default_found=true;
        if(hit.action=="a"||hit.action=="b"){assert(!default_found&&contains(old_card,hit.area.x,hit.area.y));++action_count;}
    }
    assert(action_count==2&&default_found);
    style.notifications.edge=ToastEdge::Bottom;style.notifications.anchor=Align::Start;
    auto bottom=render_notices(800,600,28,style,{older,newer});assert(bottom);
    assert(bottom->box.x==10&&bottom->box.y+bottom->box.height==590);
    assert(bottom->cards[0].y+bottom->cards[0].height==590);
    style.edge=PanelEdge::Bottom;
    auto reserved=render_notices(800,600,28,style,{older,newer});assert(reserved&&reserved->box.y+reserved->box.height==562);
    style.notifications.newest_first=false;
    auto oldest=render_notices(800,600,28,style,{older,newer});assert(oldest&&oldest->ids[0]==1);
    auto decorated=style;
    ToastLayer layer;
    layer.fill=0x40b030ff;layer.width=100;layer.height=0;
    layer.align=Align::End;layer.x=20;layer.valign=Align::Center;
    decorated.notifications.appearance.layers=std::vector<ToastLayer>{layer};
    auto deco=render_notices(800,600,28,decorated,{older});
    assert(deco);
    auto card=deco->cards.front();
    assert(pixel(*deco,card.x+card.width-25,card.y+2)==0xff40b030);
    assert(pixel(*deco,card.x+card.width-1,card.y)==0); // round corner clipped
    assert(!render_notices(30,40,28,style,{older,newer}));
    assert(!render_notices(800,600,28,style,{}));
}
