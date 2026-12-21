#include "eidos.hpp"
#include <algorithm>
#include <cassert>
#include <fstream>
#include <stdexcept>
#include <string>
using namespace rift::eidos;
int main(int argc, char** argv) {
    Style style;
    auto p = render(220, style.height, style, {});
    if (p.argb == render(220,28,style,{1}).argb) return 1;
    if (p.argb.back() != 0xff171a21 || p.argb == render(220,28,style,{0,{1}}).argb ||
        render(220,28,style,{0,{1}}).argb == render(220,28,style,{0,{2}}).argb) return 1;
    auto translucent = style;
    translucent.background = 0xff000080;
    if (render(1,1,translucent,{}).argb[0] != 0x80800000) return 1;
    for (auto width : {0, max_width+1}) {
        try { render(width, 20, style, {0,{1}}); return 1; } catch (const std::invalid_argument&) {}
    }
    // Paint and hits share real IDs, preserve gaps and keep the status column
    // fixed. Desk 5 remains available even when it has no mapped window.
    PanelTargets hits;
    DeskState state{4,{0,1,0,0,0,0,0,0,2}};
    auto draw = [&](int width) { return render(width,28,style,state,{{"wifi","",Signal::On}},&hits); };
    auto base=draw(700);
    const auto full_hits=hits;
    for(std::size_t i=0;i<rift::workspace_count;++i) {
        const auto r=hits.desks[i];
        if (i!=1 && i!=4 && i!=8) {
            if(r.width || r.height) return 1;
            continue;
        }
        if (r.width<18 || r.x+r.width>hits.status_left || hits.desk_at(r.x+r.width/2.,14)!=i ||
            hits.desk_at(r.x+r.width,14) || hits.desk_at(r.x,r.y+r.height)) return 1;
    }
    if(!(hits.desks[1].x<hits.desks[4].x && hits.desks[4].x<hits.desks[8].x)) return 1;
    state.mapped[1]=0;
    auto fewer=draw(700);
    if(base.argb==fewer.argb || hits.desks[1].width || hits.status_left!=full_hits.status_left ||
       hits.desk_at(full_hits.desks[8].x+1,14)) return 1;
    for(int y=0;y<28;++y)
        if(!std::equal(base.argb.begin()+700*y+hits.status_left,base.argb.begin()+700*(y+1),
                       fewer.argb.begin()+700*y+hits.status_left)) return 1;
    state.mapped[1]=3; auto plain=draw(700); state.mapped[1]=55;
    if(plain.argb!=draw(700).argb) return 1;
    style.panel.desk_marks=true;
    auto capped=draw(700);
    if(capped.argb==plain.argb) return 1;
    state.mapped[1]=3;
    if(capped.argb!=draw(700).argb) return 1;
    style.panel.desk_marks=false;
    // Accent affects only the slim marker, not a cell background or its number.
    style.panel.desk_accent=0xff0000ff;
    const auto tinted=draw(700);
    style.panel.desk_accent=0x00ff00ff;
    const auto other=draw(700);
    const auto active=hits.desks[state.active];
    int changed=0;
    for(int y=0;y<28;++y) for(int x=0;x<700;++x) if(tinted.argb[y*700+x]!=other.argb[y*700+x]) {
        if(x<active.x || x>=active.x+active.width || y<21 || y>=23) return 1;
        ++changed;
    }
    if(changed!=20) return 1;
    // Narrow layouts never invent IDs or make a visible label switch to
    // another desk. All nine current labels must still render distinctly.
    for(const auto align:{Align::Start,Align::Center,Align::End}) {
        style.panel.align=align;
        std::vector<std::vector<std::uint32_t>> labels;
        for(std::size_t i=0;i<rift::workspace_count;++i) {
            state.active=i;
            auto tiny=draw(30);
            if(std::ranges::find(labels,tiny.argb)!=labels.end()) return 1;
            labels.push_back(std::move(tiny.argb));
            for(int width:{12,30,42,66,100}) {
                draw(width);
                int hits_count=0,last_x=-1;
                for(std::size_t id=0;id<rift::workspace_count;++id) {
                    const auto r=hits.desks[id];
                    if(!r.width) continue;
                    if((id!=i && !state.mapped[id]) || r.x<=last_x ||
                       r.x+r.width>hits.status_left || hits.desk_at(r.x+r.width/2.,14)!=id) return 1;
                    ++hits_count;last_x=r.x;
                }
                if(!hits.desks[i].width || (width<=42 && hits_count!=1)) return 1;
            }
        }
    }
    style=Style{};
    // Each built-in glyph is distinct, confined to its square and evenly
    // weighted. The tray uses the configured foreground, not baked-in white.
    style.foreground=0x9de653ff;
    const auto empty=render(700,28,style,{}).argb;
    std::vector<std::vector<std::uint32_t>> masks;
    for (const auto* key : {"wifi","bluetooth","network","ethernet","speaker","mute","bell","bell-off","keyboard",
                            "clock","battery","sun","music","moon","cpu"}) {
        const auto row=render(700,28,style,{},{{key,"",Signal::On}},&hits);
        if(hits.status_left!=668) return 1;
        std::vector<std::uint32_t> mask;
        for(int y=0;y<28;++y) for(int x=674;x<700;++x) {
            const auto idx=700*y+x;
            const auto v=row.argb[idx];
            if (v!=empty[idx]) {
                if (y<6 || y>=22 || x>=690 || ((v>>8)&255)<((v>>16)&255)) return 1;
            }
            mask.push_back(v);
        }
        if(std::ranges::count(mask,0xff171a21)>26*28-15 ||
           std::ranges::count(mask,0xff171a21)<26*28-150 ||
           std::ranges::find(masks,mask)!=masks.end()) return 1;
        masks.push_back(mask);
    }
    const auto on=render(700,28,style,{},{{"wifi","",Signal::On}}).argb;
    const auto off=render(700,28,style,{},{{"wifi","",Signal::Off}}).argb;
    const auto unknown=render(700,28,style,{},{{"wifi","",Signal::Unknown}}).argb;
    if(on==off || on==unknown || off==unknown) return 1;

    const std::vector<Widget> tray{{"wifi","",Signal::On},{"bluetooth","",Signal::On}};
    const auto normal=render(700,28,style,state,tray,&hits);
    const auto quick_left=hits.status_left;
    const auto en=render(700,28,style,state,tray,&hits,"en");
    const auto ru=render(700,28,style,state,tray,&hits,"ru");
    const auto other_layout=render(700,28,style,state,tray,&hits,"#3");
    if (hits.status_left!=quick_left || en.argb==ru.argb || en.argb==normal.argb ||
        ru.argb==other_layout.argb || other_layout.argb==normal.argb) return 1;
    // The divider moves left to frame the combined cluster; the two icons stay fixed.
    for (int y=0;y<28;++y)
        if (!std::equal(normal.argb.begin()+700*y+quick_left+6,normal.argb.begin()+700*(y+1),
                        en.argb.begin()+700*y+quick_left+6)) return 1;
    const auto only_layout=render(700,28,style,state,{},&hits,"en");
    if (hits.status_left!=700 || only_layout.argb==render(700,28,style,state).argb) return 1;
    for (const int width : {12,30,42,66,100}) {
        const auto plain=render(width,28,style,state,tray,&hits);
        const auto plain_hits=hits;
        const auto compact=render(width,28,style,state,tray,&hits,"ru");
        if (plain.argb!=compact.argb || hits.status_left!=plain_hits.status_left ||
            hits.desks!=plain_hits.desks) return 1;
    }

    auto distributed=tray;
    distributed[0].zone=WidgetZone::Left; distributed[1].zone=WidgetZone::Center;
    distributed.push_back({"sun","",Signal::On});
    for (int w: {28,50,90,160,301,700}) {
        (void)render(w,28,style,state,distributed,&hits,"en");
        auto left=hits.extra_widgets[0], center=hits.extra_widgets[1];
        if (w==700 && (!left.width || !center.width || center.x+center.width/2!=350)) return 1;
        for (auto r:hits.desks) if (r.width) {
            for(int x=r.x;x<r.x+r.width;++x) if(hits.status_at(x,14)) return 1;
        }
        for(auto r:hits.extra_widgets) if(r.width && (!hits.status_at(r.x+r.width/2,14) ||
                r.x<0 || r.x+r.width>hits.status_left)) return 1;
    }
    // The title is never markup, strips title controls and survives bad UTF-8.
    if (panel_title("  <Dev>\t\nТест\x1b \xe2\x80\xae")!="<Dev> Тест" ||
        panel_title("A\xff" "B")!="AB" ||
        panel_title(std::string(511,'x')+"я")!=std::string(511,'x')) return 1;
    style.panel.focus_header=true;
    style.panel.align=Align::End; // Ignored for the centered workspace group.
    style.panel.padding=22;
    std::vector<Widget> profile{
        {"cpu","1%",Signal::On}, {"music","Название песни",Signal::On},
        {"clock","20:15",Signal::On}, {"ethernet","",Signal::On}, {"bluetooth","",Signal::On},
    };
    profile[0].zone=profile[1].zone=WidgetZone::Left;
    profile[2].zone=WidgetZone::Center;
    DeskState active_desk{0,{2,0,0,0,1}};
    for (const int w : {12,30,50,90,120,240,480,1920}) {
        const auto first=render(w,40,style,active_desk,profile,&hits,"ru","<Dev> Терминал");
        const auto previous=hits;
        int left=w,right=0;
        for (auto r:hits.desks) if(r.width) {
            left=std::min(left,r.x); right=std::max(right,r.x+r.width);
            for (int x=r.x;x<r.x+r.width;++x) if (hits.status_at(x,20)) return 1;
        }
        if (!hits.desks[0].width || std::abs(left+right-w)>1) return 1;
        if (w==1920 && (!hits.desks[4].width || !hits.extra_widgets[0].width ||
                        !hits.extra_widgets[1].width)) return 1;
        auto count=active_desk; ++count.mapped[0];
        if (first.argb!=render(w,40,style,count,profile,nullptr,"ru","<Dev> Терминал").argb) return 1;
        const auto renamed=render(w,40,style,active_desk,profile,&hits,"ru","Тест редактора");
        if (previous.desks!=hits.desks || (w==1920 && renamed.argb==first.argb)) return 1;
        auto changed_track=profile; changed_track[1].text="Нет музыки";
        render(w,40,style,active_desk,changed_track,&hits,"ru","Тест редактора");
        if (previous.desks!=hits.desks) return 1;
    }
    if (render(1920,40,style,active_desk,profile).argb!=
        render(1920,40,style,active_desk,profile,nullptr,{},"  ").argb) return 1;
    // Decorations are display-only: pixels, parser and click targets are independent.
    auto decorated=style;
    auto& d=decorated.panel;
    d.inset_x=4; d.inset_y=3; d.stroke_width=1; d.stroke=0x40b090ff;
    d.radius=14; d.active_ink=0x351222ff; d.desk_underline=false;
    PanelLayer group; group.anchor=PanelAnchor::Left; group.height=24;
    group.radius=9; group.fill=0xbc7240ff;
    d.layers.push_back(group);
    PanelLayer badge; badge.anchor=PanelAnchor::Active; badge.width=20;
    badge.height=22; badge.ellipse=true; badge.fill=0xff8090ff; d.layers.push_back(badge);
    PanelLayer line; line.align=Align::End; line.x=-8; line.width=4; line.height=2;
    line.fill=0xffeeeeff; d.layers.push_back(line);
    for (int w: {1,8,50,1280}) {
        PanelTargets before,after;
        const auto plain=render(w,40,style,active_desk,profile,&before,"ru","Example");
        const auto art=render(w,40,decorated,active_desk,profile,&after,"ru","Example");
        if (before.desks!=after.desks || before.status_left!=after.status_left ||
            before.extra_widgets!=after.extra_widgets || art.argb.front()!=0) return 1;
        if(w==1280 && (art.argb==plain.argb || art.argb[3*w+w/2]!=0xff40b090 ||
            std::ranges::count(art.argb,0xffff8090)<20 || std::ranges::count(art.argb,0xffbc7240)<20)) return 1;
    }
    if (argc == 1) return 0;
    if (argc != 7 && argc != 8) return 2;
    style.background = std::stoul(argv[5], nullptr, 16);
    style.foreground = std::stoul(argv[6], nullptr, 16);
    p = render(std::stoi(argv[2]),std::stoi(argv[3]),style,{0,{std::stoul(argv[4])}},
               argc==8?tray:std::vector<Widget>{},nullptr,argc==8?argv[7]:"");
    std::ofstream out(argv[1], std::ios::binary);
    out << "P6\n" << p.width << ' ' << p.height << "\n255\n";
    for (auto v : p.argb) {
        const unsigned char rgb[]{static_cast<unsigned char>(v>>16),static_cast<unsigned char>(v>>8),
                                  static_cast<unsigned char>(v)};
        out.write(reinterpret_cast<const char*>(rgb), 3);
    }
    out.close();
    return !out;
}
