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
    // Paint and input geometry move together. Gaps never switch desktops or
    // intercept status widgets. A hidden desk changes the strip independently.
    PanelTargets hits;
    DeskState state{4,{0,1,0,0,2,0,0,0,0}};
    auto draw = [&](int width) { return render(width,28,style,state,{{"wifi","",Signal::On}},&hits); };
    auto base=draw(700);
    for(std::size_t i=0;i<rift::workspace_count;++i) {
        const auto r=hits.desks[i];
        if (r.width<18 || r.x+r.width>hits.status_left || hits.desk_at(r.x+r.width/2.,14)!=i ||
            hits.desk_at(r.x+r.width,14) || hits.desk_at(r.x,r.y+r.height)) return 1;
    }
    state.mapped[1]=0;
    if(base.argb==draw(700).argb) return 1;
    state.mapped[1]=3; auto capped=draw(700); state.mapped[1]=55;
    if(capped.argb!=draw(700).argb) return 1;
    style.panel.desk_marks=false;
    if(capped.argb==draw(700).argb) return 1;
    // At 30 px the current-number/next button must still reach all nine.
    for(std::size_t i=0;i<rift::workspace_count;++i) {
        state.active=i; draw(30); auto next=(i+1)%rift::workspace_count;
        const auto r=hits.desks[next]; if(r.width<12 || hits.desk_at(r.x+1,14)!=next) return 1;
    }
    style=Style{};
    // Each built-in glyph is distinct, confined to its square and evenly
    // weighted. The tray uses the configured foreground, not baked-in white.
    style.foreground=0x9de653ff;
    const auto empty=render(700,28,style,{}).argb;
    std::vector<std::vector<std::uint32_t>> masks;
    for (const auto* key : {"wifi","bluetooth","network","speaker","mute","bell","bell-off","keyboard",
                            "clock","battery","sun","music","moon"}) {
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

    if (argc == 1) return 0;
    if (argc != 7) return 2;
    style.background = std::stoul(argv[5], nullptr, 16);
    style.foreground = std::stoul(argv[6], nullptr, 16);
    p = render(std::stoi(argv[2]), std::stoi(argv[3]), style, {0,{std::stoul(argv[4])}});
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
