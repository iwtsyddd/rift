#pragma once
#include "layout.hpp"
#include <algorithm>
namespace rift {
// A compositor may offer less than a client's minimum on a tiny output.
// Never invert clamp bounds; use logical window geometry, not buffer pixels.
inline Rect fit_float(Rect r, Rect area, Size minimum, Size maximum) {
    if (area.width < 1 || area.height < 1) return {};
    auto dim=[](int v,int lo,int hi,int cap) {
        const int upper=hi>0 ? std::min(cap,hi) : cap;
        return std::clamp(v,std::clamp(lo,1,upper),upper);
    };
    r.width=dim(r.width,minimum.width,maximum.width,area.width);
    r.height=dim(r.height,minimum.height,maximum.height,area.height);
    r.x=std::clamp(r.x,area.x,area.x+area.width-r.width);
    r.y=std::clamp(r.y,area.y,area.y+area.height-r.height);
    return r;
}
}
