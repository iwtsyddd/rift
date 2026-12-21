#include "theme.hpp"
#include <cassert>
#include <cmath>
#include <cstdlib>
#include <iostream>
using namespace rift;
using namespace rift::eidos;
using namespace rift::motion;
#define CHECK(v) do { if (!(v)) { std::cerr << "check failed at " << __LINE__ << '\n'; return 1; } } while (false)
int main() {
    Style current; std::string err;
    CHECK(current.animations.close && current.animations.close->ms == 120);
    CHECK(sample(*current.animations.close,0) == Pose{});
    CHECK(sample(*current.animations.close,1).opacity == 0);
    // A visible response after one 60 Hz refresh, without removing the
    // intermediate fade frames or changing the final uniform close scale.
    const auto first=sample(*current.animations.close,(1000./60)/current.animations.close->ms);
    CHECK(first.opacity > .83 && first.opacity < .89);
    CHECK(sample(*current.animations.close,1).scale == .97);
    CHECK(parse_theme("return {animations={close={duration_ms=450,ease='in-out',keyframes={{at=0},{at=1,opacity=0}}}}}",current,err));
    CHECK(current.animations.close->ms == 450 && sample(*current.animations.close,.25).opacity > .8);
    CHECK(parse_theme("return {animations={focus='none'}}",current,err));
    CHECK(current.animations.close->ms == 120); // an unrelated override must not disable close
    CHECK(parse_theme(R"(return {animations={open={duration_ms=830,ease="linear",keyframes={
        {at=0,x=-128,scale=.5,opacity=0}, {at=.5,x=8,scale=1.1,opacity=.8}, {at=1}}},
        retile={preset="glide",ease="in-out"}, focus="none",close="slide"},effect="effects/x.frag"})",current,err));
    const auto& t=*current.animations.open;
    CHECK(t.ms==830 && t.count==3 && current.animations.close->ms && !current.animations.focus->ms);
    const auto p=sample(t,.25);
    CHECK(std::abs(p.x+60)<1e-8 && std::abs(p.scale-.8)<1e-8 && std::abs(p.opacity-.4)<1e-8);
    CHECK((transform({10,12,100,60},p)==Rect{-40,18,80,48}));
    CHECK(sample(t,1)==Pose{} && sample(t,2)==Pose{} && sample(t,-1)==t.keys[0].pose);
    auto old=current;
    for (auto src : {"return {animations=0}","return {animations={extra='none'}}",
        "return {animations={open='missing'}}","return {animations={open={keyframes={{at=0},{at=.1},{at=.1},{at=1}}}}}",
        "return {animations={open={keyframes={{at=0},{at=1,opacity=.999}}}}}",
        "return {animations={close={keyframes={{at=0,x=-2},{at=1}}}}}",
        "return {animations={open={keyframes={{at=0},{at=1},bad=true}}}}",
        "return {animations={focus={keyframes={{at=0},[100]={at=1}}}}}",
        "return {animations={focus={keyframes={{at=0,x=0/0},{at=1}}}}}",
        "return {animations={focus={keyframes={{at=0,scale=1/0},{at=1}}}}}",
        "return {animations={focus={keyframes={{at=0,opacity='0'},{at=1}}}}}",
        "return {animations={retile={keyframes={{at=0,progress=.5},{at=1}}}}}",
        "return {animations={open={duration_ms=100.25}}}", "return {animations={focus={duration_ms=2001}}}",
        "return {animations={open={ease='unknown'}}}","return {animations={focus={z=0}}}",
        "return {effect='bad\\0path'}","return {effect=99}","return {effect=''}",
        "local k={}; for i=1,17 do k[i]={at=(i-1)/16} end; return {animations={focus={keyframes=k}}}"}) {
        CHECK(!parse_theme(src,current,err) && !err.empty() && current==old);
    }
    for (auto e : {Event::Open,Event::Close,Event::Retile,Event::Focus})
        for (auto n : {"pop","fade","glide","slide","pulse","none"}) CHECK(preset(e,n));
    CHECK(parse_theme("return { animations={open='none',close='none',focus='none',retile='none'} }",current,err));
    CHECK(!current.animations.open->ms && !current.animations.close->ms && !current.animations.retile->ms);
}
