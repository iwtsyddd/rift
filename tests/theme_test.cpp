#include "theme.hpp"
#include <iostream>
using namespace rift::eidos;
int main() {
    Style current;
    std::string err;
    if (!parse_theme("local size = 9; return {height = 4*size, edge='bottom', background='#10203040', foreground='#abcdEF', border_width=8, border_active='#bbccdd09', border_inactive='#123456', open_duration_ms=1000, layout_duration_ms=95, open_mode='scale'}",current,err) ||
        current.edge != rift::PanelEdge::Bottom || current.height != 36 ||
        current.border_width != 8 || current.border_active != 0xbbccdd09 || current.border_inactive != 0x123456ff ||
        current.open_mode != OpenMode::Scale || current.layout_duration_ms != 95 || current.open_duration_ms != 1000 || current.background != 0x10203040 || current.foreground != 0xabcdefff) return 1;
    if (!parse_theme("return {panel={font='Monospace Bold',font_size=16,align='end',radius=9,padding=8,desk_radius=4,desk_accent='#ddaabb',desk_marks=false},"
        "launcher={show_icons=true,width=540,height=272,font='Sans 14',anchor='start',input='#11223399',"
        "border_width=0,background='#102030',foreground='#cddcde',duration_ms=80,ease='in-out'}}",current,err) ||
        current.panel.font != "Monospace Bold" || current.panel.font_size != 16 || current.panel.align != Align::End ||
        current.panel.desk_radius != 4 || current.panel.desk_accent != 0xddaabbff || current.panel.desk_marks ||
        current.panel.radius != 9 || current.panel.padding != 8 || current.launcher.width != 540 ||
        !current.launcher.show_icons || current.launcher.height != 272 || current.launcher.anchor != Align::Start || current.launcher.input != 0x11223399 ||
        current.launcher.background != 0x102030ff || current.launcher.foreground != 0xcddcdeff ||
        current.launcher.border_width != 0 || current.launcher.duration_ms != 80 || current.launcher.ease != Ease::InOut)
        return 1;
    if (!parse_theme("return {wallpaper={path='pictures/ridge.png',color='#123456'}}",current,err) ||
        current.wallpaper.path != "pictures/ridge.png" || current.wallpaper.color != 0x123456ff ||
        current.background != Style{}.background) return 1;
    if (current.wallpaper.quality != WallpaperQuality::Original) return 1;
    const auto implicit_original = current;
    if (!parse_theme("return {wallpaper={path='pictures/ridge.png',color='#123456',quality='economy'}}",current,err) ||
        current.wallpaper.quality != WallpaperQuality::Economy || current == implicit_original) return 1;
    if (!parse_theme("return {wallpaper={path='pictures/ridge.png',color='#123456',quality='original'}}",current,err) ||
        current != implicit_original) return 1;
    if (!parse_theme("return {wallpaper={color='#151515ff'}}",current,err) ||
        !current.wallpaper.path.empty() || current.wallpaper.color != 0x151515ff) return 1;
    if (!parse_theme("return {panel={inset_x=5,inset_y=4,stroke_width=1,stroke='#112233',"
        "active_ink='#778899',desk_underline=false,layers={{anchor='bar',shape='ellipse',align='end',"
        "x=-2,y=1,width=4,height=3,fill='#aabbcc',stroke='#ddeeff',stroke_width=1},"
        "{anchor='active',radius=12,fill='#ccddee33'}}}}",current,err) ||
        current.panel.layers.size()!=2 || !current.panel.layers[0].ellipse ||
        current.panel.layers[0].align!=Align::End || current.panel.layers[0].x!=-2 ||
        current.panel.layers[1].anchor!=PanelAnchor::Active || current.panel.layers[1].fill!=0xccddee33 ||
        current.panel.stroke!=0x112233ff || current.panel.desk_underline) return 1;
    if (!parse_theme("return {keyboard={repeat_rate=37,repeat_delay_ms=230}}",current,err) ||
        current.keyboard != rift::KeyRepeatSettings{37,230}) return 1;
    if (!parse_theme("return {keyboard={repeat_rate=0,repeat_delay_ms=0}}",current,err) ||
        current.keyboard != rift::KeyRepeatSettings{0,0}) return 1;
    auto old = current;
    for (auto bad : {"return {", "while true do end", "local s='xxxxxxxx'; while true do s=s..s end",
         "return {panel={layers={[2]={}}}}","return {panel={layers={[1]={},label={}}}}",
         "return {panel={layers={function() end}}}","return {panel={layers={{stroke_width=12}}}}",
         "return {panel={layers={{shape='cube'}}}}","return {panel={layers={{anchor='mouse'}}}}",
         "return {panel={layers={{radius=3,unknown=true}}}}","return {panel={inset_y=50}}",
         "local t={} for i=1,33 do t[i]={} end return {panel={layers=t}}",
         "return {keyboard=3}","return {keyboard={rate=3}}","return {keyboard={repeat_rate=201}}",
         "return {keyboard={repeat_rate=-1}}","return {keyboard={repeat_rate='30'}}",
         "return {keyboard={repeat_delay_ms=5001}}","return {keyboard={repeat_delay_ms=2.5}}",
         "return {panel={desk_radius=41}}","return {panel={desk_accent=false}}","return {panel={desk_marks=1}}",
         "return {wallpaper={quality='low'}}","return {wallpaper={quality=false}}",
         "return {wallpaper='ridge.png'}","return {wallpaper={mode='stretch'}}",
         "return {wallpaper={path=true}}","return {wallpaper={path=''}}",
         "return {wallpaper={path='a\\0b'}}","return {wallpaper={path='a\\nb'}}",
         "return {wallpaper={path='https://invalid/ridge.png'}}","return {wallpaper={color='#12121280'}}",
         "return {panel=1}", "return {launcher=function() end}", "return {panel={font_size=0}}",
         "return {panel={font='  '}}", "return {panel={font='a\\0b'}}", "return {launcher={anchor='west'}}",
         "return {launcher={radius=-1}}", "return {launcher={width=999999999}}", "return {launcher={border='#zzff00'}}",
         "return {launcher={show_icons=1}}", "return {launcher={unknown=1}}", "return {launcher={duration_ms=1.5}}", "return {launcher={ease='bounce'}}",
         "return {edge='left'}", "return 42", "return {}, {}", "return {height=4}", "return {height=80.5}",
         "return {foreground='#abcd'}", "return {background='#12345g'}", "return {extra=1}",
         "return {border_width=-1}", "return {border_width=9}", "return {border_width=1.5}",
         "return {open_mode='zoom'}", "return {open_mode=1}", "return {layout_duration_ms=-1}",
         "return {layout_duration_ms=1001}", "return {layout_duration_ms=.5}", "return {open_duration_ms=1001}", "return {open_duration_ms='0'}", "return {open_duration_ms=-1}",
         "return {border_inactive='#zz33ff'}", "return {border_active=42}", "return {1,2}", "return {height='36'}", "\033Lua", "return os.execute('')",
         "return io.open('')", "return require('os')", "return debug.sethook()", "return load('')",
         "return dofile('')", "return package.loadlib('','')", "return coroutine.create(function() end)"}) {
        if (parse_theme(bad,current,err) || current != old || err.empty()) { std::cerr << bad; return 1; }
    }
    if (parse_theme(std::string(16385,' '),current,err) || current != old) return 1;
    if (!parse_theme("return {border_width=0,open_duration_ms=0}",current,err) || current.border_width || current.open_duration_ms) return 1;
    if (!parse_theme("return {}",current,err) || current != Style{}) return 1;
}
