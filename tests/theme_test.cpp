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
    if(!parse_theme(R"lua(return {
        background='#202122',foreground='#dedede',
        panel={font='Monospace',font_size=15,padding=13,radius=9},
        notifications={width=420,margin=14,visible=4,gap=6,edge='bottom',anchor='start',order='oldest',
          background='#112233',foreground='#abcdef',
          low_ms=1200,normal_ms=4000,critical_ms=0,
          appearance={padding=18,border_width=2,accent_width=3,accent='#1111aa',accent_side='end',
            body_lines=4,icon_size=36,icon_side='end',show_app=true,show_icon=false,icon_fallback=true,
            show_close=false,close_glyph='x',close_color='#aa2222',
            title={font='Serif Bold',font_size=24,align='center',color='#bbccdd'},
            body={align='end'}, layers={{width=100,height=15,x=-5,y=6,radius=8,fill='#11223366',align='end',valign='start'}},
            app={font_size=11},
            actions={font='Sans',font_size=12,color='#ffeedd',background='#102030',radius=6,gap=4,height=28,align='center'}},
          low={foreground='#224466',body={font_size=10}},
          normal={radius=11,layers={}},
          critical={foreground='#aa2233',accent='#ff0000',radius=20,show_icon=true,
            title={font_size=26},actions={height=44},layers={{fill='#ff0000aa'}}},
          enter={duration_ms=80,offset_x=-20,offset_y=9,alpha_from=0.2,alpha_to=0.9,ease='linear'},
          exit={duration_ms=100,offset_x=14,alpha_from=1,alpha_to=0,ease='in-out'}
        }
    })lua",current,err)) {std::cerr<<err;return 1;}
    const auto& toast=current.notifications;
    const auto low=current.toast_visual(0), normal=current.toast_visual(1), critical=current.toast_visual(2);
    if(toast.width!=420||toast.margin!=14||toast.visible!=4||toast.gap!=6||
       toast.edge!=ToastEdge::Bottom||toast.anchor!=Align::Start||toast.newest_first||
       toast.low_ms!=1200||toast.normal_ms!=4000||toast.critical_ms||
       toast.enter.duration_ms!=80||toast.enter.offset_x!=-20||toast.enter.offset_y!=9||
       toast.enter.alpha_from!=0.2||toast.enter.alpha_to!=0.9||toast.enter.ease!=Ease::Linear||
       toast.exit.duration_ms!=100||toast.exit.offset_x!=14||toast.exit.alpha_to!=0||toast.exit.ease!=Ease::InOut||
       normal.background!=0x112233ff||normal.foreground!=0xabcdefff||normal.body.color!=0xabcdefff||
       normal.padding!=18||normal.radius!=11||normal.border_width!=2||normal.accent_width!=3||normal.accent!=0x1111aaff||
       normal.accent_side!=Align::End||normal.body_lines!=4||normal.icon_size!=36||normal.icon_side!=Align::End||
       !normal.show_app||normal.show_icon||!normal.icon_fallback||normal.show_close||normal.close_glyph!="x"||
       normal.close_color!=0xaa2222ff||normal.title.font!="Serif Bold"||normal.title.font_size!=24||
       normal.title.align!=Align::Center||normal.title.color!=0xbbccddff||normal.body.font!="Monospace"||
       normal.body.font_size!=15||normal.body.align!=Align::End||normal.app.font_size!=11||
       normal.actions.font!="Sans"||normal.actions.font_size!=12||normal.actions.radius!=6||
       normal.actions.gap!=4||normal.actions.height!=28||normal.actions.background!=0x102030ff||
       normal.actions.color!=0xffeeddff||normal.actions.align!=Align::Center||
       low.radius!=9||low.foreground!=0x224466ff||low.body.color!=0x224466ff||low.body.font_size!=10||
       critical.foreground!=0xaa2233ff||critical.body.color!=0xaa2233ff||critical.accent!=0xff0000ff||
       critical.radius!=20||!critical.show_icon||critical.title.font_size!=26||
       critical.title.font!="Serif Bold"||critical.title.color!=0xbbccddff||critical.actions.height!=44||
       critical.actions.radius!=6||!normal.layers.empty()||low.layers.size()!=1||
       low.layers[0]!=ToastLayer{100,15,-5,6,8,0x11223366,Align::End,Align::Start}||
       critical.layers.size()!=1||critical.layers[0].fill!=0xff0000aa||critical.layers[0].width!=0||
       critical.layers[0].height!=0||critical.layers[0].align!=Align::Center) return 1;
    if(!parse_theme("return {tray_menu={hover='#224466',separator='#557788',disabled='#aabbcc',row_radius=9,separator_width=2,separator_height=11,inset=6}}",current,err)||
       current.tray_menu.hover!=0x224466ff||current.tray_menu.separator!=0x557788ff||
       current.tray_menu.disabled!=0xaabbccff||current.tray_menu.row_radius!=9||
       current.tray_menu.separator_width!=2||current.tray_menu.separator_height!=11||current.tray_menu.inset!=6)return 1;
    const auto menu_style=current;
    if(parse_theme("return {tray_menu={separator_width=5}}",current,err)||current!=menu_style)return 1;
    const auto good_toast=current;
    for(const char* bad : {
        "return {notifications=false}", "return {notifications={width=119}}",
        "return {notifications={visible=6}}","return {notifications={edge='left'}}",
        "return {notifications={gap=33}}","return {notifications={order='random'}}",
        "return {notifications={low_ms=-1}}","return {notifications={critical_ms=3600001}}",
        "return {notifications={appearance={layers=false}}}",
        "return {notifications={appearance={layers={[2]={}}}}}",
        "return {notifications={appearance={layers={{width=721}}}}}",
        "return {notifications={appearance={layers={{height=1025}}}}}",
        "return {notifications={appearance={layers={{radius=97}}}}}",
        "return {notifications={appearance={layers={{fill='red'}}}}}",
        "return {notifications={appearance={layers={{align='left'}}}}}",
        "return {notifications={appearance={layers={{valign='bottom'}}}}}",
        "return {notifications={appearance={layers={{unknown=true}}}}}",
        "local t={} for i=1,9 do t[i]={} end return {notifications={appearance={layers=t}}}",
        "return {notifications={appearance={unknown=1}}}",
        "return {notifications={appearance={icon_side='center'}}}",
        "return {notifications={normal={title={font_size=49}}}}",
        "return {notifications={critical={body_lines=6}}}",
        "return {notifications={appearance={show_close=0}}}",
        "return {notifications={appearance={close_glyph=''}}}",
        "return {notifications={appearance={actions={background='#z00000'}}}}",
        "return {notifications={appearance={actions={height=81}}}}",
        "return {notifications={appearance={actions={gap=-1}}}}",
        "return {notifications={enter={ease='spring'}}}",
        "return {notifications={exit={offset_x=257}}}",
        "return {notifications={enter={duration_ms=1001}}}",
        "return {notifications={exit={alpha_from='0.5'}}}",
        "return {notifications={exit={alpha_to=0/0}}}"
    }) if(parse_theme(bad,current,err)||current!=good_toast||err.empty()){std::cerr<<bad;return 1;}
    // Old themes inherit the panel and continue to specify only flat colors.
    if(!parse_theme("return {panel={font='Serif',font_size=18,padding=20,radius=7},notifications={width=300,anchor='center',background='#123456',foreground='#eeeeee'}}",current,err))return 1;
    auto legacy=current.toast_visual(1);
    if(current.notifications.width!=300||current.notifications.anchor!=Align::Center||
       legacy.background!=0x123456ff||legacy.title.color!=0xeeeeeeff||legacy.title.font!="Serif"||
       legacy.title.font_size!=18||legacy.padding!=16||legacy.radius!=7||legacy.body_lines!=1||
       legacy.show_app||legacy.icon_fallback) return 1;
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
