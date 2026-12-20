#include "theme.hpp"
#include <lua.hpp>
#include <array>
#include <cerrno>
#include <charconv>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <limits>
#include <memory>
#include <sys/stat.h>
#include <unistd.h>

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
        if (key == "height") {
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
        else return luaL_error(l,"unknown style field");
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
    if (path.empty() || path.front()!='/') { error="theme path must be absolute"; return false; }
    // O_NONBLOCK prevents waiting on a FIFO before we can reject non-regular files.
    int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
    if (fd < 0) { error = std::strerror(errno); return false; }
    struct stat st{};
    if (fstat(fd,&st) != 0 || !S_ISREG(st.st_mode) || st.st_uid != geteuid() ||
        (st.st_mode & (S_IWGRP|S_IWOTH)) || st.st_size > static_cast<off_t>(byte_limit)) {
        close(fd); error="expected a small regular file owned by you and not writable by others"; return false;
    }
    std::array<char,byte_limit+1> buf;
    size_t n = 0;
    while (n < buf.size()) {
        auto got = read(fd,buf.data()+n,buf.size()-n);
        if (got < 0 && errno == EINTR) continue;
        if (got < 0) { error = std::strerror(errno); close(fd); return false; }
        if (!got) break;
        n += static_cast<size_t>(got);
    }
    close(fd);
    return parse_theme({buf.data(),n},out,error);
}
std::string theme_path() {
    if (auto* p = std::getenv("RIFT_THEME"); p && *p) return p;
    if (auto* p = std::getenv("XDG_CONFIG_HOME"); p && *p=='/') return std::string(p)+"/rift/theme.lua";
    if (auto* p = std::getenv("HOME"); p && *p=='/') return std::string(p)+"/.config/rift/theme.lua";
    return {};
}
}
