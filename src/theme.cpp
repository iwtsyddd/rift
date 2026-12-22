#include "theme.hpp"
#include "motion_lua.hpp"
#include "config_file.hpp"
#include <lua.hpp>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <cerrno>
#include <sys/stat.h>
#include <glib.h>
#include <memory>

namespace rift::eidos {
namespace {
constexpr std::size_t byte_limit = 16 * 1024, memory_limit = 512 * 1024;
struct Context {
    std::string_view source;
    Style style{};
    std::size_t used{};
};
void* allocate(void* data, void* ptr, std::size_t old, std::size_t size) {
    auto& used = static_cast<Context*>(data)->used;
    if (!ptr) old = 0; // For new Lua objects osize is a type tag.
    if (!size) { used -= old; std::free(ptr); return nullptr; }
    if (size > memory_limit - (used - old)) return nullptr;
    void* next = std::realloc(ptr, size);
    if (next) used = used - old + size;
    return next;
}
void timeout(lua_State* l, lua_Debug*) { luaL_error(l, "theme instruction limit"); }
std::string_view string_at(lua_State* l, int index) {
    if (lua_type(l,index) != LUA_TSTRING) luaL_error(l, "expected a string");
    std::size_t n{};
    auto* p = lua_tolstring(l, index, &n);
    return {p, n};
}
std::uint32_t parse_color(lua_State* l) {
    auto s = string_at(l,-1);
    if ((s.size() != 7 && s.size() != 9) || s[0] != '#')
        luaL_error(l,"expected #RRGGBB or #RRGGBBAA");
    std::uint32_t rgb{};
    auto end = s.data()+s.size();
    auto r = std::from_chars(s.data()+1, end, rgb, 16);
    if (r.ec != std::errc{} || r.ptr != end) luaL_error(l,"invalid color");
    return s.size()==7 ? ((rgb<<8) | 255) : rgb;
}
// Helpers run under lua_pcall: do not leave owning C++ temporaries live across Lua errors.
int number(lua_State* l, const char* field, int lo, int hi) {
    auto n = lua_tointeger(l,-1);
    if (!lua_isinteger(l,-1) || n < lo || n > hi)
        luaL_error(l,"%s must be an integer in %d..%d",field,lo,hi);
    return static_cast<int>(n);
}
Align alignment(lua_State* l) {
    const auto v = string_at(l,-1);
    if (v == "start") return Align::Start;
    if (v == "center") return Align::Center;
    if (v == "end") return Align::End;
    luaL_error(l,"expected start, center or end");
    return Align::Start;
}
void font(lua_State* l, std::string& out) {
    const auto v = string_at(l,-1);
    if (v.empty() || v.size() > 96 || !g_utf8_validate(v.data(),v.size(),nullptr) ||
        v.find_first_of("\t\r\n") != v.npos || v.find_first_not_of(' ') == v.npos)
        luaL_error(l,"font must be a nonempty single-line UTF-8 description (at most 96 bytes)");
    out.assign(v);
}
void panel_layers(lua_State* l, PanelStyle& panel) {
    const int list=lua_gettop(l);
    if (!lua_istable(l,list)) luaL_error(l,"panel.layers must be an array");
    const auto count=lua_rawlen(l,list);
    if (count>32) luaL_error(l,"panel.layers limit is 32");
    // Disallow sparse arrays and fields outside the array.
    lua_pushnil(l);
    while (lua_next(l,list)) {
        const auto i=lua_tointeger(l,-2);
        if (!lua_isinteger(l,-2) || i<1 || static_cast<size_t>(i)>count)
            luaL_error(l,"panel.layers must be a dense array");
        lua_pop(l,1);
    }
    for (size_t i=1;i<=count;++i) {
        lua_rawgeti(l,list,static_cast<lua_Integer>(i));
        const int node=lua_gettop(l);
        if (!lua_istable(l,node)) luaL_error(l,"panel layer must be a table");
        auto& a=panel.layers.emplace_back();
        lua_pushnil(l);
        while (lua_next(l,node)) {
            const auto key=string_at(l,-2);
            if (key=="anchor") {
                const auto v=string_at(l,-1);
                if (v=="bar") a.anchor=PanelAnchor::Bar;
                else if (v=="left") a.anchor=PanelAnchor::Left;
                else if (v=="center") a.anchor=PanelAnchor::Center;
                else if (v=="right") a.anchor=PanelAnchor::Right;
                else if (v=="desks") a.anchor=PanelAnchor::Desks;
                else if (v=="active") a.anchor=PanelAnchor::Active;
                else luaL_error(l,"unknown panel layer anchor");
            } else if (key=="shape") {
                const auto v=string_at(l,-1);
                if (v!="rect" && v!="ellipse") luaL_error(l,"unknown panel layer shape");
                a.ellipse=v=="ellipse";
            } else if (key=="align") a.align=alignment(l);
            else if (key=="x") a.x=number(l,"layer.x",-2048,2048);
            else if (key=="y") a.y=number(l,"layer.y",-80,80);
            else if (key=="width") a.width=number(l,"layer.width",0,4096);
            else if (key=="height") a.height=number(l,"layer.height",0,80);
            else if (key=="radius") a.radius=number(l,"layer.radius",0,80);
            else if (key=="stroke_width") a.stroke_width=number(l,"layer.stroke_width",0,8);
            else if (key=="fill") a.fill=parse_color(l);
            else if (key=="stroke") a.stroke=parse_color(l);
            else luaL_error(l,"unknown panel layer field");
            lua_pop(l,1);
        }
        lua_pop(l,1);
    }
}
void section(lua_State* l, Style& s, bool panel) {
    const int table = lua_gettop(l);
    if (!lua_istable(l,table)) luaL_error(l,"%s must be a table",panel?"panel":"launcher");
    lua_pushnil(l);
    while (lua_next(l,table)) {
        const auto k = string_at(l,-2);
        if (panel) {
            auto& p = s.panel;
            if (k == "font") font(l,p.font);
            else if (k == "font_size") p.font_size = number(l,"panel.font_size",8,48);
            else if (k == "padding") p.padding = number(l,"panel.padding",0,96);
            else if (k == "radius") p.radius = number(l,"panel.radius",0,40);
            else if (k == "inset_x") p.inset_x=number(l,"panel.inset_x",0,32);
            else if (k == "inset_y") p.inset_y=number(l,"panel.inset_y",0,16);
            else if (k == "stroke_width") p.stroke_width=number(l,"panel.stroke_width",0,8);
            else if (k == "stroke") p.stroke=parse_color(l);
            else if (k == "active_ink") p.active_ink=parse_color(l);
            else if (k == "layers") panel_layers(l,p);
            else if (k == "desk_radius") p.desk_radius = number(l,"panel.desk_radius",0,40);
            else if (k == "desk_accent") p.desk_accent = parse_color(l);
            else if (k == "desk_marks" || k == "focus_header" || k == "desk_underline") {
                if (!lua_isboolean(l,-1)) luaL_error(l,"panel.%s must be a boolean",lua_tostring(l,-2));
                (k == "desk_marks" ? p.desk_marks : k == "desk_underline" ? p.desk_underline : p.focus_header) = lua_toboolean(l,-1);
            }
            else if (k == "align") p.align = alignment(l);
            else luaL_error(l,"unknown panel field: %s",lua_tostring(l,-2));
        } else {
            auto& a = s.launcher;
            struct Metric { const char* name; int& value; int lo, hi; };
            const Metric metrics[] = {
                {"width",a.width,160,1600},{"height",a.height,100,1000},
                {"padding",a.padding,0,40},{"text_padding",a.text_padding,0,40},
                {"row_height",a.row_height,16,96},{"row_gap",a.row_gap,0,24},
                {"input_height",a.input_height,18,96},{"gap",a.gap,0,32},
                {"radius",a.radius,0,64},{"item_radius",a.item_radius,0,48},
                {"border_width",a.border_width,0,8},{"margin",a.margin,0,128},
                {"duration_ms",a.duration_ms,0,1000},
            };
            bool matched = false;
            for (const auto& m : metrics) if (k == m.name) {
                m.value = number(l,m.name,m.lo,m.hi); matched=true; break;
            }
            if (!matched) {
                if (k == "font") font(l,a.font);
                else if (k == "show_icons") {
                    if (!lua_isboolean(l,-1)) luaL_error(l,"launcher.show_icons must be boolean");
                    a.show_icons=lua_toboolean(l,-1);
                }
                else if (k == "anchor") a.anchor = alignment(l);
                else if (k == "background") a.background = parse_color(l);
                else if (k == "foreground") a.foreground = parse_color(l);
                else if (k == "border") a.border = parse_color(l);
                else if (k == "input") a.input = parse_color(l);
                else if (k == "placeholder") a.placeholder = parse_color(l);
                else if (k == "input_text") a.input_text = parse_color(l);
                else if (k == "selected_bg") a.selected_bg = parse_color(l);
                else if (k == "selected_text") a.selected_text = parse_color(l);
                else if (k == "error") a.error = parse_color(l);
                else if (k == "ease") {
                    const auto v = string_at(l,-1);
                    if (v == "linear") a.ease = Ease::Linear;
                    else if (v == "out-cubic") a.ease = Ease::OutCubic;
                    else if (v == "in-out") a.ease = Ease::InOut;
                    else luaL_error(l,"launcher.ease must be linear, out-cubic or in-out");
                } else luaL_error(l,"unknown launcher field: %s",lua_tostring(l,-2));
            }
        }
        lua_pop(l,1);
    }
}
bool toast_bool(lua_State* l) {
    if(!lua_isboolean(l,-1))luaL_error(l,"notification setting must be a boolean");
    return lua_toboolean(l,-1);
}
Align toast_side(lua_State* l) {
    auto v=alignment(l);
    if(v==Align::Center)luaL_error(l,"expected start or end");
    return v;
}
bool text_patch_field(lua_State* l,std::string_view k,ToastTextPatch& p) {
    if(k=="font")font(l,p.font.emplace());
    else if(k=="font_size")p.font_size=number(l,"notifications.font_size",8,48);
    else if(k=="color")p.color=parse_color(l);
    else if(k=="align")p.align=alignment(l);
    else return false;
    return true;
}
void text_patch(lua_State* l,ToastTextPatch& p,ToastActionPatch* a=nullptr) {
    const int table=lua_gettop(l);
    if(!lua_istable(l,table))luaL_error(l,"notification text style must be a table");
    lua_pushnil(l);
    while(lua_next(l,table)) {
        auto k=string_at(l,-2);
        if(!text_patch_field(l,k,p)) {
            if(a && k=="background")a->background=parse_color(l);
            else if(a && k=="radius")a->radius=number(l,"notifications.actions.radius",0,40);
            else if(a && k=="gap")a->gap=number(l,"notifications.actions.gap",0,24);
            else if(a && k=="height")a->height=number(l,"notifications.actions.height",12,80);
            else luaL_error(l,"unknown notification text style field");
        }
        lua_pop(l,1);
    }
}
void toast_layers(lua_State* l,ToastPatch& p) {
    const auto list=lua_gettop(l);
    if(!lua_istable(l,list))luaL_error(l,"notifications.layers must be an array");
    const auto count=lua_rawlen(l,list);
    if(count>8)luaL_error(l,"notifications.layers limit is 8");
    lua_pushnil(l);
    while(lua_next(l,list)) {
        const auto i=lua_tointeger(l,-2);
        if(!lua_isinteger(l,-2)||i<1||static_cast<std::size_t>(i)>count)
            luaL_error(l,"notifications.layers must be a dense array");
        lua_pop(l,1);
    }
    auto& layers=p.layers.emplace();
    for(std::size_t i=1;i<=count;++i) {
        lua_rawgeti(l,list,static_cast<lua_Integer>(i));
        const auto node=lua_gettop(l);
        if(!lua_istable(l,node))luaL_error(l,"notification layer must be a table");
        auto& layer=layers.emplace_back();
        lua_pushnil(l);
        while(lua_next(l,node)) {
            auto k=string_at(l,-2);
            if(k=="width")layer.width=number(l,"notifications.layer.width",0,720);
            else if(k=="height")layer.height=number(l,"notifications.layer.height",0,1024);
            else if(k=="x")layer.x=number(l,"notifications.layer.x",-720,720);
            else if(k=="y")layer.y=number(l,"notifications.layer.y",-1024,1024);
            else if(k=="radius")layer.radius=number(l,"notifications.layer.radius",0,96);
            else if(k=="fill")layer.fill=parse_color(l);
            else if(k=="align")layer.align=alignment(l);
            else if(k=="valign")layer.valign=alignment(l);
            else luaL_error(l,"unknown notification layer field");
            lua_pop(l,1);
        }
        lua_pop(l,1);
    }
}
void toast_patch(lua_State* l,ToastPatch& p) {
    const int table=lua_gettop(l);
    if(!lua_istable(l,table))luaL_error(l,"notification appearance must be a table");
    lua_pushnil(l);
    while(lua_next(l,table)) {
        auto k=string_at(l,-2);
        if(k=="background")p.background=parse_color(l);
        else if(k=="foreground")p.foreground=parse_color(l);
        else if(k=="border")p.border=parse_color(l);
        else if(k=="accent")p.accent=parse_color(l);
        else if(k=="close_color")p.close_color=parse_color(l);
        else if(k=="padding")p.padding=number(l,"notifications.padding",0,40);
        else if(k=="radius")p.radius=number(l,"notifications.radius",0,64);
        else if(k=="border_width")p.border_width=number(l,"notifications.border_width",0,8);
        else if(k=="accent_width")p.accent_width=number(l,"notifications.accent_width",0,16);
        else if(k=="body_lines")p.body_lines=number(l,"notifications.body_lines",1,5);
        else if(k=="icon_size")p.icon_size=number(l,"notifications.icon_size",8,96);
        else if(k=="accent_side")p.accent_side=toast_side(l);
        else if(k=="icon_side")p.icon_side=toast_side(l);
        else if(k=="show_app")p.show_app=toast_bool(l);
        else if(k=="show_icon")p.show_icon=toast_bool(l);
        else if(k=="icon_fallback")p.icon_fallback=toast_bool(l);
        else if(k=="show_close")p.show_close=toast_bool(l);
        else if(k=="close_glyph") {
            auto v=string_at(l,-1);
            if(v.empty()||v.size()>24||v.find(char(0))!=v.npos||!g_utf8_validate(v.data(),v.size(),nullptr)||
                v.find_first_of("\t\r\n")!=v.npos||v.find_first_not_of(' ')==v.npos)
                luaL_error(l,"notifications.close_glyph must be 1..24 bytes of visible UTF-8");
            p.close_glyph.emplace(v);
        } else if(k=="layers")toast_layers(l,p);
        else if(k=="title")text_patch(l,p.title);
        else if(k=="body")text_patch(l,p.body);
        else if(k=="app")text_patch(l,p.app);
        else if(k=="actions")text_patch(l,p.actions,&p.actions);
        else luaL_error(l,"unknown notification appearance field");
        lua_pop(l,1);
    }
}
double toast_alpha(lua_State* l) {
    const double v=lua_tonumber(l,-1);
    if(lua_type(l,-1)!=LUA_TNUMBER||!std::isfinite(v)||v<0||v>1)
        luaL_error(l,"notification alpha must be a number in 0..1");
    return v;
}
void toast_animation(lua_State* l,ToastAnimation& a) {
    const int table=lua_gettop(l);
    if(!lua_istable(l,table))luaL_error(l,"notification animation must be a table");
    lua_pushnil(l);
    while(lua_next(l,table)) {
        auto k=string_at(l,-2);
        if(k=="duration_ms")a.duration_ms=number(l,"notifications.animation.duration_ms",0,1000);
        else if(k=="offset_x")a.offset_x=number(l,"notifications.animation.offset_x",-256,256);
        else if(k=="offset_y")a.offset_y=number(l,"notifications.animation.offset_y",-256,256);
        else if(k=="alpha_from")a.alpha_from=toast_alpha(l);
        else if(k=="alpha_to")a.alpha_to=toast_alpha(l);
        else if(k=="ease"){
            auto v=string_at(l,-1);
            if(v=="linear")a.ease=Ease::Linear;
            else if(v=="out-cubic")a.ease=Ease::OutCubic;
            else if(v=="in-out")a.ease=Ease::InOut;
            else luaL_error(l,"notification ease must be linear, out-cubic or in-out");
        } else luaL_error(l,"unknown notification animation field");
        lua_pop(l,1);
    }
}
void notifications(lua_State* l,ToastStyle& t) {
    if(!lua_istable(l,-1))luaL_error(l,"notifications must be a table");
    const int table=lua_gettop(l);
    lua_pushnil(l);
    while(lua_next(l,table)){
        auto k=string_at(l,-2);
        if(k=="width")t.width=number(l,"notifications.width",120,720);
        else if(k=="margin")t.margin=number(l,"notifications.margin",0,64);
        else if(k=="visible")t.visible=number(l,"notifications.visible",1,5);
        else if(k=="gap")t.gap=number(l,"notifications.gap",0,32);
        else if(k=="anchor")t.anchor=alignment(l);
        else if(k=="edge"){
            auto v=string_at(l,-1);
            if(v=="panel")t.edge=ToastEdge::Panel;
            else if(v=="top")t.edge=ToastEdge::Top;
            else if(v=="bottom")t.edge=ToastEdge::Bottom;
            else luaL_error(l,"notifications.edge must be panel, top or bottom");
        } else if(k=="order"){
            auto v=string_at(l,-1);
            if(v=="newest")t.newest_first=true;
            else if(v=="oldest")t.newest_first=false;
            else luaL_error(l,"notifications.order must be newest or oldest");
        } else if(k=="background")t.background=parse_color(l);
        else if(k=="foreground")t.foreground=parse_color(l);
        else if(k=="appearance")toast_patch(l,t.appearance);
        else if(k=="low")toast_patch(l,t.low);
        else if(k=="normal")toast_patch(l,t.normal);
        else if(k=="critical")toast_patch(l,t.critical);
        else if(k=="low_ms")t.low_ms=number(l,"notifications.low_ms",0,3600000);
        else if(k=="normal_ms")t.normal_ms=number(l,"notifications.normal_ms",0,3600000);
        else if(k=="critical_ms")t.critical_ms=number(l,"notifications.critical_ms",0,3600000);
        else if(k=="enter")toast_animation(l,t.enter);
        else if(k=="exit")toast_animation(l,t.exit);
        else luaL_error(l,"unknown notifications field");
        lua_pop(l,1);
    }
}
void keyboard(lua_State* l, KeyRepeatSettings& settings) {
    const int table = lua_gettop(l);
    if (!lua_istable(l,table)) luaL_error(l,"keyboard must be a table");
    lua_pushnil(l);
    while (lua_next(l,table)) {
        const auto key = string_at(l,-2);
        if (key == "repeat_rate") settings.rate = number(l,"keyboard.repeat_rate",0,200);
        else if (key == "repeat_delay_ms") settings.delay_ms = number(l,"keyboard.repeat_delay_ms",0,5000);
        else luaL_error(l,"unknown keyboard field");
        lua_pop(l,1);
    }
}
void wallpaper(lua_State* l, WallpaperStyle& style) {
    const int table = lua_gettop(l);
    if (!lua_istable(l,table)) luaL_error(l,"wallpaper must be a table");
    lua_pushnil(l);
    while (lua_next(l,table)) {
        const auto key = string_at(l,-2);
        if (key == "path") {
            const auto v = string_at(l,-1);
            if (v.empty() || v.size()>1024 || v.find_first_of("\r\n")!=v.npos ||
                v.find(char(0))!=v.npos || v.find("://")!=v.npos)
                luaL_error(l,"expected a local wallpaper path (up to 1024 bytes)");
            style.path.assign(v);
        } else if (key == "color") {
            const auto color = parse_color(l);
            if ((color & 255) != 255) luaL_error(l,"wallpaper.color must be opaque");
            style.color=color;
        } else if (key == "quality") {
            const auto v = string_at(l,-1);
            if (v == "original") style.quality = WallpaperQuality::Original;
            else if (v == "economy") style.quality = WallpaperQuality::Economy;
            else luaL_error(l,"wallpaper.quality must be original or economy");
        } else luaL_error(l,"unknown wallpaper field");
        lua_pop(l,1);
    }
}
void tray_menu(lua_State* l,TrayMenuStyle& s) {
    const int table=lua_gettop(l);
    if(!lua_istable(l,table))luaL_error(l,"tray_menu must be a table");
    lua_pushnil(l);
    while(lua_next(l,table)) {
        const auto key=string_at(l,-2);
        if(key=="hover")s.hover=parse_color(l);
        else if(key=="separator")s.separator=parse_color(l);
        else if(key=="disabled")s.disabled=parse_color(l);
        else if(key=="row_radius")s.row_radius=number(l,"tray_menu.row_radius",0,32);
        else if(key=="separator_height")s.separator_height=number(l,"tray_menu.separator_height",1,32);
        else if(key=="separator_width")s.separator_width=number(l,"tray_menu.separator_width",0,4);
        else if(key=="inset")s.inset=number(l,"tray_menu.inset",2,16);
        else luaL_error(l,"unknown tray_menu field");
        lua_pop(l,1);
    }
}
// Runs inside lua_pcall. Do not keep nontrivial C++ locals across Lua errors.
int decode(lua_State* l) {
    auto& c = *static_cast<Context*>(lua_touserdata(l,1));
    lua_settop(l,0);
    if (luaL_loadbufferx(l,c.source.data(),c.source.size(),"theme","t") != LUA_OK)
        return lua_error(l);
    lua_sethook(l, timeout, LUA_MASKCOUNT, 50000);
    lua_call(l,0,LUA_MULTRET);
    if (lua_gettop(l)!=1 || !lua_istable(l,1))
        return luaL_error(l,"return one style table");
    lua_pushnil(l);
    while (lua_next(l,1)) {
        auto key = string_at(l,-2);
        if (key == "panel" || key == "launcher") section(l,c.style,key == "panel");
        else if (key == "notifications") notifications(l,c.style.notifications);
        else if (key == "tray_menu") tray_menu(l,c.style.tray_menu);
        else if (key == "animations") motion::decode_tracks(l,c.style.animations);
        else if (key == "keyboard") keyboard(l,c.style.keyboard);
        else if (key == "wallpaper") wallpaper(l,c.style.wallpaper);
        else if (key == "effect") {
            const auto path = string_at(l,-1);
            if (path.empty() || path.size()>1024 || path.find_first_of("\r\n")!=path.npos ||
                path.find(char(0))!=path.npos)
                return luaL_error(l,"invalid GLSL effect file name");
            c.style.effect.assign(path);
        }
        else if (key == "height") {
            if (!lua_isinteger(l,-1)) return luaL_error(l,"height must be an integer");
            auto h = lua_tointeger(l,-1);
            if (h < min_height || h > max_height) return luaL_error(l,"height outside 18..80");
            c.style.height = static_cast<int>(h);
        } else if (key == "edge") {
            auto edge = string_at(l,-1);
            if (edge == "top") c.style.edge = PanelEdge::Top;
            else if (edge == "bottom") c.style.edge = PanelEdge::Bottom;
            else return luaL_error(l,"edge must be top or bottom");
        } else if (key == "background") c.style.background = parse_color(l);
        else if (key == "foreground") c.style.foreground = parse_color(l);
        else if (key == "border_active") c.style.border_active = parse_color(l);
        else if (key == "border_inactive") c.style.border_inactive = parse_color(l);
        else if (key == "open_mode") {
            auto mode = string_at(l,-1);
            if (mode == "fade") c.style.open_mode = OpenMode::Fade;
            else if (mode == "scale") c.style.open_mode = OpenMode::Scale;
            else if (mode == "fade-scale") c.style.open_mode = OpenMode::FadeScale;
            else return luaL_error(l,"open_mode must be fade, scale or fade-scale");
        } else if (key == "border_width" || key == "open_duration_ms" || key == "layout_duration_ms") {
            const bool width = key == "border_width";
            if (!lua_isinteger(l,-1)) return luaL_error(l,"expected integer width or duration");
            const auto v = lua_tointeger(l,-1);
            if (v < 0 || v > (width ? 8 : 1000))
                return luaL_error(l, width ? "border_width outside 0..8" : "duration outside 0..1000 ms");
            auto& field = width ? c.style.border_width : key == "open_duration_ms" ?
                c.style.open_duration_ms : c.style.layout_duration_ms;
            field = static_cast<int>(v);
        } else return luaL_error(l,"unknown style field");
        lua_pop(l,1);
    }
    return 0;
}
}
bool parse_theme(std::string_view src, Style& out, std::string& error) {
    if (src.empty() || src.size() > byte_limit) { error="empty or oversized theme"; return false; }
    Context c{src};
#if LUA_VERSION_NUM == 505
    lua_State* raw = lua_newstate(allocate, &c, luaL_makeseed(nullptr));
#elif LUA_VERSION_NUM == 504
    lua_State* raw = lua_newstate(allocate, &c);
#else
#error "Eidos requires Lua 5.4 or 5.5"
#endif
    std::unique_ptr<lua_State, decltype(&lua_close)> l{raw, lua_close};
    if (!raw) { error="cannot allocate Lua state"; return false; }
    // No luaL_openlibs: no I/O, imports, debug, dynamic loader or callbacks.
    lua_pushcfunction(raw, decode);
    lua_pushlightuserdata(raw, &c);
    if (lua_pcall(raw,1,0,0) != LUA_OK) {
        const char* message = lua_tostring(raw,-1);
        error = message ? std::string(message).substr(0,200) : "invalid theme";
        return false;
    }
    out = c.style;
    error.clear();
    return true;
}
bool load_theme(const std::string& path, Style& out, std::string& error) {
    auto text = read_config(path, error);
    return text && parse_theme(*text, out, error);
}
std::string theme_path() {
    if (auto* p = std::getenv("RIFT_STYLE"); p && *p) return p;
    if (auto* p = std::getenv("RIFT_THEME"); p && *p) return p;
    auto path = config_path("style.lua");
    struct stat st{};
    // Only absence falls back. A broken or insecure style is never bypassed.
    if (!path.empty() && lstat(path.c_str(),&st) < 0 && errno == ENOENT) return config_path("theme.lua");
    return path;
}
}
