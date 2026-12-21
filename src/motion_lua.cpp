#include "motion_lua.hpp"
namespace rift::motion {
namespace {
std::string_view str(lua_State* l, int i) {
    if (lua_type(l,i)!=LUA_TSTRING) luaL_error(l,"animation field must be a string");
    size_t n{}; const char* p=lua_tolstring(l,i,&n); return {p,n};
}
double range(lua_State* l, const char* name, double lo, double hi) {
    const double n=lua_tonumber(l,-1);
    if (lua_type(l,-1)!=LUA_TNUMBER || !std::isfinite(n) || n<lo || n>hi)
        luaL_error(l,"invalid animation %s",name);
    return n;
}
Ease ease(lua_State* l) {
    const auto s=str(l,-1);
    if (s=="linear") return Ease::Linear;
    if (s=="in-cubic") return Ease::In;
    if (s=="out-cubic") return Ease::Out;
    if (s=="in-out") return Ease::Smooth;
    luaL_error(l,"unknown animation ease"); return {};
}
Track named(lua_State* l, Event e) {
    const auto result=preset(e,str(l,-1));
    if (!result) luaL_error(l,"unknown animation preset");
    return *result;
}
void read_keys(lua_State* l, Track& t, Ease base) {
    if (!lua_istable(l,-1)) luaL_error(l,"keyframes must be an array");
    const int arr=lua_gettop(l);
    const auto n=lua_rawlen(l,arr);
    if (n<2 || n>t.keys.size()) luaL_error(l,"expected 2..16 keyframes");
    lua_pushnil(l);
    while (lua_next(l,arr)) {
        const auto idx=lua_tointeger(l,-2);
        if (!lua_isinteger(l,-2) || idx<1 || static_cast<size_t>(idx)>n)
            luaL_error(l,"keyframes must be a dense array");
        lua_pop(l,1);
    }
    t.count=n;
    for (unsigned i=0;i<n;++i) {
        lua_rawgeti(l,arr,i+1);
        if (!lua_istable(l,-1)) luaL_error(l,"keyframe must be a table");
        auto& k=t.keys[i];
        k=Key{.at=-1,.ease=base};
        k.pose.progress=-1;
        const int frame=lua_gettop(l);
        lua_pushnil(l);
        while (lua_next(l,frame)) {
            const auto f=str(l,-2);
            if (f=="at") k.at=range(l,"at",0,1);
            else if (f=="x") k.pose.x=range(l,"x",-2048,2048);
            else if (f=="y") k.pose.y=range(l,"y",-2048,2048);
            else if (f=="scale") k.pose.scale=range(l,"scale",.05,2);
            else if (f=="opacity") k.pose.opacity=range(l,"opacity",0,1);
            else if (f=="progress") k.pose.progress=range(l,"progress",0,1);
            else if (f=="ease") k.ease=ease(l);
            else luaL_error(l,"unknown keyframe field");
            lua_pop(l,1);
        }
        if ((i==0 && k.at!=0) || (i && k.at<=t.keys[i-1].at) || (i==n-1 && k.at!=1))
            luaL_error(l,"keyframe times must increase from 0 to 1");
        if (k.pose.progress<0) k.pose.progress=k.at;
        lua_pop(l,1);
    }
}
Track track(lua_State* l, Event e) {
    if (lua_type(l,-1)==LUA_TSTRING) return named(l,e);
    if (!lua_istable(l,-1)) luaL_error(l,"animation must be a preset or table");
    const int tab=lua_gettop(l);
    lua_getfield(l,tab,"preset");
    Track t=lua_isnil(l,-1) ? *preset(e,"glide") : named(l,e);
    lua_pop(l,1);
    Ease base=Ease::Out;
    lua_getfield(l,tab,"ease"); if (!lua_isnil(l,-1)) base=ease(l); lua_pop(l,1);
    for (unsigned i=0;i<t.count;++i) t.keys[i].ease=base;
    lua_pushnil(l);
    while (lua_next(l,tab)) {
        const auto f=str(l,-2);
        if (f=="duration_ms") {
            if (!lua_isinteger(l,-1)) luaL_error(l,"duration_ms must be an integer");
            t.ms=static_cast<int>(range(l,"duration_ms",0,2000));
        } else if (f=="keyframes") read_keys(l,t,base);
        else if (f!="preset" && f!="ease") luaL_error(l,"unknown animation field");
        lua_pop(l,1);
    }
    if (!t.count && t.ms) luaL_error(l,"enabled animation needs keyframes");
    if (t.count) {
        const auto p=(e==Event::Close ? t.keys[0] : t.keys[t.count-1]).pose;
        if (p.scale!=1 || p.opacity!=1 || p.x!=0 || p.y!=0 ||
            (e==Event::Retile && (t.keys[0].pose.progress!=0 || p.progress!=1)))
            luaL_error(l,"animation must meet the resting pose at its boundary");
    }
    return t;
}
}
void decode_tracks(lua_State* l, Settings& out) {
    if (!lua_istable(l,-1)) luaL_error(l,"animations must be a table");
    const int tab=lua_gettop(l); lua_pushnil(l);
    while (lua_next(l,tab)) {
        const auto f=str(l,-2);
        if (f=="open") out.open=track(l,Event::Open);
        else if (f=="close") out.close=track(l,Event::Close);
        else if (f=="retile") out.retile=track(l,Event::Retile);
        else if (f=="focus") out.focus=track(l,Event::Focus);
        else luaL_error(l,"unknown animation event");
        lua_pop(l,1);
    }
}
}
