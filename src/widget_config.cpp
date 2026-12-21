#include "quick.hpp"
#include <lua.hpp>
#include <glib.h>
#include <algorithm>
#include <cstdlib>
#include <memory>

namespace rift::eidos {
bool widget_text(std::string_view s, std::size_t limit) {
    if (s.size() > limit || !g_utf8_validate(s.data(), s.size(), nullptr)) return false;
    for (auto p = s.data(); p != s.data() + s.size(); p = g_utf8_next_char(p)) {
        auto c = g_utf8_get_char(p);
        if (g_unichar_iscntrl(c) || c == 0x2028 || c == 0x2029) return false;
    }
    return true;
}
namespace {
constexpr std::size_t heap_limit = 512*1024;
struct Context {
    std::string_view src;
    const Sample& sample;
    std::vector<WidgetSpec> specs{};
    std::vector<CardSpec> cards=default_cards();
    QuickStyle quick{};
    std::size_t heap{};
};
void* alloc(void* ctx, void* ptr, std::size_t old, std::size_t n) {
    auto& heap = static_cast<Context*>(ctx)->heap;
    if (!ptr) old = 0;
    if (!n) { std::free(ptr); heap -= old; return nullptr; }
    if (n > heap_limit - (heap-old)) return nullptr;
    auto* out = std::realloc(ptr,n);
    if (out) heap = heap-old+n;
    return out;
}
void stop(lua_State* l, lua_Debug*) { luaL_error(l,"widget instruction limit"); }
std::string_view str(lua_State* l, int i) {
    if (lua_type(l,i) != LUA_TSTRING) luaL_error(l,"expected widget string");
    std::size_t n{};
    auto* p = lua_tolstring(l,i,&n);
    return {p,n};
}
const char* name(Signal v) {
    return v == Signal::On ? "on" : v == Signal::Off ? "off" : "unknown";
}
bool filename(std::string_view s) {
    return s.size() > 3 && s.size() <= 64 && s.ends_with(".py") &&
        s.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-.",0) == s.npos &&
        s.front() != '.' && s.find("..") == s.npos;
}
constexpr std::array control_names{
    std::pair{"decrease", ControlId::Decrease}, std::pair{"increase", ControlId::Increase},
    std::pair{"mute", ControlId::Mute}, std::pair{"outputs", ControlId::Outputs},
    std::pair{"previous", ControlId::Previous}, std::pair{"play_pause", ControlId::PlayPause},
    std::pair{"next", ControlId::Next}, std::pair{"toggle", ControlId::ToggleDnd},
};
bool allowed(Kind kind, ControlId id) {
    switch (kind) {
    case Kind::Audio:
        return id == ControlId::Decrease || id == ControlId::Increase ||
               id == ControlId::Mute || id == ControlId::Outputs;
    case Kind::Backlight: return id == ControlId::Decrease || id == ControlId::Increase;
    case Kind::Music: return id == ControlId::Previous || id == ControlId::PlayPause || id == ControlId::Next;
    case Kind::Dnd: return id == ControlId::ToggleDnd;
    default: return false;
    }
}
size_t array_size(lua_State* l, int arr, size_t max, const char* message) {
    if (!lua_istable(l,arr)) luaL_error(l,"%s",message);
    const auto count=lua_rawlen(l,arr);
    if (count>max) luaL_error(l,"%s",message);
    size_t entries=0;
    lua_pushnil(l);
    while (lua_next(l,arr)) {
        if (!lua_isinteger(l,-2) || lua_tointeger(l,-2)<1 || size_t(lua_tointeger(l,-2))>count)
            luaL_error(l,"%s",message);
        ++entries;
        lua_pop(l,1);
    }
    if (entries!=count) luaL_error(l,"%s",message);
    return count;
}
std::string_view caption(lua_State* l, int index, size_t max) {
    auto value=str(l,index);
    if (value.empty() || !widget_text(value,max)) luaL_error(l,"invalid quick label");
    return value;
}
int bounded(lua_State* l, int index, int low, int high) {
    if (!lua_isinteger(l,index) || lua_tointeger(l,index)<low || lua_tointeger(l,index)>high)
        luaL_error(l,"quick dimension out of bounds");
    return static_cast<int>(lua_tointeger(l,index));
}
void read_controls(lua_State* l, int arr, CardSpec& spec) {
    const auto count=array_size(l,arr,4,"expected a dense array of up to four quick controls");
    auto& controls=spec.controls.emplace();
    for (size_t j=1;j<=count;++j) {
        lua_rawgeti(l,arr,j);
        const bool table=lua_istable(l,-1);
        if (table) lua_getfield(l,-1,"id");
        auto name=str(l,-1);
        auto it=std::ranges::find_if(control_names,[name](auto entry){return entry.first==name;});
        if (it==control_names.end() || !allowed(spec.kind,it->second))
            luaL_error(l,"control not allowed for this quick card");
        auto id=it->second;
        if (std::ranges::find(controls,id,&ControlSpec::id)!=controls.end())
            luaL_error(l,"duplicate quick control");
        auto& control=controls.emplace_back(ControlSpec{id,{}});
        if (table) {
            lua_pop(l,1);
            const int tbl=lua_gettop(l);
            lua_pushnil(l);
            while (lua_next(l,tbl)) {
                auto k=str(l,-2);
                if (k=="label") control.label=caption(l,-1,24);
                else if (k!="id") luaL_error(l,"unknown quick control field");
                lua_pop(l,1);
            }
        }
        lua_pop(l,1);
    }
}
void read_cards(lua_State* l, int arr, std::vector<CardSpec>& cards) {
    const auto count=array_size(l,arr,kind_names.size(),"expected a dense array of quick cards");
    cards.clear(); cards.reserve(count);
    for (size_t j=1;j<=count;++j) {
        lua_rawgeti(l,arr,j);
        const bool table=lua_istable(l,-1);
        if (table) lua_getfield(l,-1,"kind");
        auto it=std::ranges::find(kind_names,str(l,-1));
        if (it==kind_names.end()) luaL_error(l,"unknown quick card");
        auto k=static_cast<Kind>(it-kind_names.begin());
        if (std::ranges::find(cards,k,&CardSpec::kind)!=cards.end()) luaL_error(l,"duplicate quick card");
        auto& spec=cards.emplace_back(); spec.kind=k;
        if (table) {
            lua_pop(l,1);
            const int tbl=lua_gettop(l);
            lua_pushnil(l);
            while (lua_next(l,tbl)) {
                auto key=str(l,-2);
                if (key=="title") spec.title=caption(l,-1,64);
                else if (key=="controls") read_controls(l,lua_gettop(l),spec);
                else if (key=="layout") {
                    auto layout=str(l,-1);
                    if (layout=="stacked") spec.layout=CardLayout::Stacked;
                    else if (layout!="inline") luaL_error(l,"unknown quick row layout");
                } else if (key=="show_value" || key=="show_icon") {
                    if (!lua_isboolean(l,-1)) luaL_error(l,"quick visibility expects a boolean");
                    (key=="show_value"?spec.show_value:spec.show_icon)=lua_toboolean(l,-1);
                } else if (key!="kind") {
                    int idx=key=="on"?0:key=="off"?1:key=="unknown"?2:-1;
                    auto val=str(l,-1);
                    if (idx<0 || val.empty() || val.size()>64 || val.front()=='.' || val.find("..")!=val.npos ||
                        val.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-.")!=val.npos)
                        luaL_error(l,"unknown quick card field or invalid status icon");
                    spec.icons[idx]=val;
                }
                lua_pop(l,1);
            }
        }
        lua_pop(l,1);
    }
}
void read_quick(lua_State* l, int arr, Context& ctx) {
    if (!lua_istable(l,arr)) luaL_error(l,"quick expects a table");
    bool named=false;
    lua_pushnil(l);
    while (lua_next(l,arr)) {
        named |= lua_type(l,-2)==LUA_TSTRING;
        lua_pop(l,1);
    }
    if (!named) { read_cards(l,arr,ctx.cards); return; }
    lua_pushnil(l);
    while (lua_next(l,arr)) {
        auto key=str(l,-2);
        if (key=="title") ctx.quick.title=caption(l,-1,64);
        else if (key=="width") ctx.quick.width=bounded(l,-1,220,560);
        else if (key=="row_height") ctx.quick.row_height=bounded(l,-1,36,64);
        else if (key=="cards") read_cards(l,lua_gettop(l),ctx.cards);
        else luaL_error(l,"unknown quick setting");
        lua_pop(l,1);
    }
}
// All C++ ownership stays in Context across Lua's protected longjmps.
int decode(lua_State* l) {
    auto& ctx = *static_cast<Context*>(lua_touserdata(l,1));
    lua_settop(l,0);
    lua_createtable(l,0,6);
    lua_pushstring(l,name(ctx.sample.wifi)); lua_setfield(l,-2,"wifi");
    lua_pushstring(l,name(ctx.sample.bluetooth)); lua_setfield(l,-2,"bluetooth");
    lua_pushstring(l,name(ctx.sample.network.state)); lua_setfield(l,-2,"network");
    lua_pushstring(l,transport_name(ctx.sample.network.transport)); lua_setfield(l,-2,"network_type");
    lua_pushinteger(l,ctx.sample.hour); lua_setfield(l,-2,"hour");
    lua_pushinteger(l,ctx.sample.minute); lua_setfield(l,-2,"minute");
    lua_setglobal(l,"status");
    if (luaL_loadbufferx(l,ctx.src.data(),ctx.src.size(),"widgets","t") != LUA_OK)
        return lua_error(l);
    lua_sethook(l,stop,LUA_MASKCOUNT,50000);
    lua_call(l,0,LUA_MULTRET);
    if (lua_gettop(l) != 1 || !lua_istable(l,1)) return luaL_error(l,"return one widget array");
    lua_getfield(l,1,"quick");
    if (!lua_isnil(l,-1)) read_quick(l,lua_gettop(l),ctx);
    lua_pop(l,1);
    const auto n = lua_rawlen(l,1);
    if (n > 8) return luaL_error(l,"at most eight widgets");
    lua_pushnil(l);
    while (lua_next(l,1)) {
        if(lua_type(l,-2)==LUA_TSTRING && str(l,-2)=="quick"){lua_pop(l,1); continue;}
        if (!lua_isinteger(l,-2) || lua_tointeger(l,-2) < 1 ||
            static_cast<size_t>(lua_tointeger(l,-2)) > n) return luaL_error(l,"expected a dense widget array");
        lua_pop(l,1);
    }
    auto builtin=[&](Widget& w,std::string_view v) {
        if (v=="network") { w.icon=network_icon(ctx.sample.network.transport); w.state=ctx.sample.network.state; }
        else if(v=="wifi" || v=="bluetooth") { w.icon=v; w.state=v=="wifi" ? ctx.sample.wifi : ctx.sample.bluetooth; }
        else luaL_error(l,"unknown built-in widget");
    };
    int adapters{};
    for (size_t i = 1; i <= n; ++i) {
        lua_rawgeti(l,1,i);
        auto& spec = ctx.specs.emplace_back();
        if (lua_type(l,-1) == LUA_TSTRING) {
            builtin(spec.item,str(l,-1));
        } else {
            if (!lua_istable(l,-1)) return luaL_error(l,"expected a widget table");
            const int table = lua_gettop(l);
            lua_getfield(l,table,"builtin");
            if (!lua_isnil(l,-1)) builtin(spec.item,str(l,-1));
            lua_pop(l,1);
            lua_pushnil(l);
            while (lua_next(l,table)) {
                const auto k = str(l,-2);
                if (k == "every") {
                    if (!lua_isinteger(l,-1) || lua_tointeger(l,-1) < 5 || lua_tointeger(l,-1) > 3600)
                        return luaL_error(l,"every must be 5..3600 seconds");
                    spec.every = static_cast<int>(lua_tointeger(l,-1));
                } else {
                    const auto v = str(l,-1);
                    if (k == "builtin") { /* Applied before explicit fields. */ }
                    else if (k == "position") {
                        if (v=="left") spec.item.zone=WidgetZone::Left;
                        else if (v=="center") spec.item.zone=WidgetZone::Center;
                        else if (v=="right") spec.item.zone=WidgetZone::Right;
                        else return luaL_error(l,"expected position left, center or right");
                    } else if (k == "python") {
                        if (!filename(v)) return luaL_error(l,"expected a local .py basename");
                        spec.python = v;
                    } else if (k == "image") {
                        if (v.empty() || v.size()>64 || v.front()=='.' ||
                            v.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-")!=v.npos)
                            return luaL_error(l,"expected a local icon name");
                        spec.image_name = v;
                    } else if (k == "state") {
                        if (v == "on") spec.item.state = Signal::On;
                        else if (v == "off") spec.item.state = Signal::Off;
                        else if (v == "unknown") spec.item.state = Signal::Unknown;
                        else return luaL_error(l,"expected on, off or unknown");
                    } else if (k == "icon" || k == "text") {
                        if (!widget_text(v,k == "icon" ? 16 : 96)) return luaL_error(l,"invalid widget label");
                        (k == "icon" ? spec.item.icon : spec.item.text).assign(v);
                    } else return luaL_error(l,"unknown widget field");
                }
                lua_pop(l,1);
            }
            if (!spec.python.empty() && ++adapters > 2) return luaL_error(l,"at most two Python adapters");
            if (spec.image_name.empty() && spec.python.empty() && spec.item.icon.empty() && spec.item.text.empty())
                return luaL_error(l,"empty widget");
        }
        lua_pop(l,1);
    }
    return 0;
}
}
bool widget_config(std::string_view src, const Sample& sample, std::vector<WidgetSpec>& out, std::string& error) {
    return widget_config(src,sample,out,error,nullptr);
}
bool widget_config(std::string_view src, const Sample& sample, std::vector<WidgetSpec>& out, std::string& error,std::vector<CardSpec>* cards, QuickStyle* quick) {
    if (src.empty() || src.size() > 16384) { error = "empty or oversized widgets.lua"; return false; }
    Context ctx{src,sample};
#if LUA_VERSION_NUM == 505
    auto* raw = lua_newstate(alloc,&ctx,luaL_makeseed(nullptr));
#else
    auto* raw = lua_newstate(alloc,&ctx);
#endif
    std::unique_ptr<lua_State,decltype(&lua_close)> l{raw,lua_close};
    if (!l) { error = "cannot allocate widget configuration"; return false; }
    lua_pushcfunction(raw,decode);
    lua_pushlightuserdata(raw,&ctx);
    if (lua_pcall(raw,1,0,0) != LUA_OK) {
        // Do not log any script data or status labels.
        error = "invalid or over-budget widgets.lua";
        return false;
    }
    out = std::move(ctx.specs);
    if(cards)*cards=std::move(ctx.cards);
    if(quick)*quick=std::move(ctx.quick);
    error.clear();
    return true;
}
}
