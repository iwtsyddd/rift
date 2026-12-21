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

// Direction on each axis: -1 is the near edge, +1 the far edge, 0 stays put.
inline Rect resize_float(Rect from, Rect area, Size minimum, Size maximum,
                         int dx, int dy, int x_edge, int y_edge) {
    Rect anchored=area, requested=from;
    if (x_edge<0) anchored.width=from.x+from.width-area.x;
    else { anchored.x=from.x; anchored.width=area.x+area.width-from.x; }
    if (y_edge<0) anchored.height=from.y+from.height-area.y;
    else { anchored.y=from.y; anchored.height=area.y+area.height-from.y; }
    requested.width+=x_edge*dx;
    requested.height+=y_edge*dy;
    auto r=fit_float(requested,anchored,minimum,maximum);
    if (r.width<1 || r.height<1) return {};
    if (x_edge<0) r.x=from.x+from.width-r.width;
    if (y_edge<0) r.y=from.y+from.height-r.height;
    return r;
}
}
