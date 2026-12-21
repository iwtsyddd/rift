#pragma once
#include "layout.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <string_view>

namespace rift::motion {
enum class Event { Open, Close, Retile, Focus };
enum class Ease { Linear, In, Out, Smooth };
struct Pose {
    double opacity = 1, scale = 1, x = 0, y = 0, progress = 1;
    bool operator==(const Pose&) const = default;
};
struct Key {
    double at{};
    Pose pose{};
    Ease ease = Ease::Out; // Curve from the previous key to this one
    bool operator==(const Key&) const = default;
};
struct Track {
    int ms{};
    unsigned count{};
    std::array<Key,16> keys{};
    bool operator==(const Track&) const = default;
};
struct Settings {
    std::optional<Track> open;
    // Start fading on the very first refresh; only the built-in close uses
    // this curve. Explicit Lua tracks (including "none") are unchanged.
    std::optional<Track> close = Track{120, 2, {
        Key{0,{}}, Key{1,{.opacity=0,.scale=.97},Ease::Linear}
    }};
    std::optional<Track> retile, focus;
    bool operator==(const Settings&) const = default;
};
inline std::optional<Track> preset(Event e, std::string_view name) {
    if (name == "none") return Track{};
    if (name != "fade" && name != "pop" && name != "slide" &&
        name != "glide" && name != "pulse") return {};
    Pose start, end;
    start.progress = 0;
    Pose& tip = e == Event::Close ? end : start;
    if (name == "fade") tip.opacity = .18;
    if (name == "pop") { tip.opacity = .18; tip.scale = .8; }
    if (name == "slide") { tip.y = 40; tip.opacity = .25; }
    if (name == "pulse") tip.scale = .975;
    return Track{e == Event::Focus ? 115 : 180, 2, {Key{0,start},Key{1,end}}};
}
inline double curve(Ease e, double t) {
    switch (e) {
    case Ease::In: return t*t*t;
    case Ease::Out: return 1-(1-t)*(1-t)*(1-t);
    case Ease::Smooth: return t*t*(3-2*t);
    default: return t;
    }
}
// No Lua, allocation, or file access on the frame path.
inline Pose sample(const Track& a, double time) {
    if (!a.count) return {};
    if (time <= 0) return a.keys[0].pose;
    for (unsigned i=1;i<a.count;++i) {
        const auto& b = a.keys[i]; const auto& p = a.keys[i-1];
        if (time > b.at) continue;
        const double t = curve(b.ease, (time-p.at)/(b.at-p.at));
        const auto& l=p.pose; const auto& r=b.pose;
        return {std::lerp(l.opacity,r.opacity,t),std::lerp(l.scale,r.scale,t),
                std::lerp(l.x,r.x,t),std::lerp(l.y,r.y,t),std::lerp(l.progress,r.progress,t)};
    }
    return a.keys[a.count-1].pose;
}
inline Rect transform(Rect r, const Pose& p) {
    const auto w=std::max(1L,std::lround(r.width*p.scale));
    const auto h=std::max(1L,std::lround(r.height*p.scale));
    return {r.x+int(std::lround((r.width-w)*.5+p.x)),r.y+int(std::lround((r.height-h)*.5+p.y)),
            int(w),int(h)};
}
}
