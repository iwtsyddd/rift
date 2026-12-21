#include "widgets.hpp"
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
// All C++ ownership stays in Context across Lua's protected longjmps.
int decode(lua_State* l) {
    auto& ctx = *static_cast<Context*>(lua_touserdata(l,1));
    lua_settop(l,0);
    lua_createtable(l,0,4);
    lua_pushstring(l,name(ctx.sample.wifi)); lua_setfield(l,-2,"wifi");
    lua_pushstring(l,name(ctx.sample.bluetooth)); lua_setfield(l,-2,"bluetooth");
    lua_pushinteger(l,ctx.sample.hour); lua_setfield(l,-2,"hour");
    lua_pushinteger(l,ctx.sample.minute); lua_setfield(l,-2,"minute");
    lua_setglobal(l,"status");
    if (luaL_loadbufferx(l,ctx.src.data(),ctx.src.size(),"widgets","t") != LUA_OK)
        return lua_error(l);
    lua_sethook(l,stop,LUA_MASKCOUNT,50000);
    lua_call(l,0,LUA_MULTRET);
    if (lua_gettop(l) != 1 || !lua_istable(l,1)) return luaL_error(l,"return one widget array");
    const auto n = lua_rawlen(l,1);
    if (n > 8) return luaL_error(l,"at most eight widgets");
    lua_pushnil(l);
    while (lua_next(l,1)) {
        if (!lua_isinteger(l,-2) || lua_tointeger(l,-2) < 1 ||
            static_cast<size_t>(lua_tointeger(l,-2)) > n) return luaL_error(l,"expected a dense widget array");
        lua_pop(l,1);
    }
    int adapters{};
    for (size_t i = 1; i <= n; ++i) {
        lua_rawgeti(l,1,i);
        auto& spec = ctx.specs.emplace_back();
        if (lua_type(l,-1) == LUA_TSTRING) {
            const auto v = str(l,-1);
            if (v != "wifi" && v != "bluetooth") return luaL_error(l,"unknown built-in widget");
            spec.item.icon = v;
            spec.item.state = v == "wifi" ? ctx.sample.wifi : ctx.sample.bluetooth;
        } else {
            if (!lua_istable(l,-1)) return luaL_error(l,"expected a widget table");
            const int table = lua_gettop(l);
            lua_pushnil(l);
            while (lua_next(l,table)) {
                const auto k = str(l,-2);
                if (k == "every") {
                    if (!lua_isinteger(l,-1) || lua_tointeger(l,-1) < 5 || lua_tointeger(l,-1) > 3600)
                        return luaL_error(l,"every must be 5..3600 seconds");
                    spec.every = static_cast<int>(lua_tointeger(l,-1));
                } else {
                    const auto v = str(l,-1);
                    if (k == "python") {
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
    error.clear();
    return true;
}
}
