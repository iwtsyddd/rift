#include "layout.hpp"

#include <algorithm>
#include <cstddef>
#include <deque>
#include <cmath>

namespace rift {

Rect work_area(Size output, PanelReserve panel) {
    const auto width = std::max<std::int32_t>(0, output.width);
    const auto height = std::max<std::int32_t>(0, output.height);
    const auto reserve =
        panel.edge == PanelEdge::None ? 0 : std::clamp<std::int32_t>(panel.height, 0, height);
    return {0, panel.edge == PanelEdge::Top ? reserve : 0, width, height - reserve};
}

std::vector<Placement> calculate_layout(Size output, PanelReserve panel,
                                        std::span<const WindowSpec> windows,
                                        std::optional<WindowId> active, const SplitRatios& ratios, std::vector<Split>* seams) {
    std::vector<Placement> placements;
    if (seams) seams->clear();
    placements.reserve(windows.size());
    for (const WindowSpec &window : windows) {
        placements.push_back({window.id, std::nullopt});
    }

    const Rect area = work_area(output, panel);
    if (windows.empty() || area.width == 0 || area.height == 0) {
        return placements;
    }
    if (windows.size() == 1) {
        placements.front().rect = area;
        return placements;
    }

    // Split the least divided tile first. Enqueue both children, with the
    // existing client first. Focus changes cannot reshuffle the workspace
    // and appending a client changes just one existing cell.
    std::deque<std::size_t> leaves{0};
    placements.front().rect = area;
    // Identify cuts using the original balanced layout. A drag must not
    // change the split topology simply because a tile became narrower.
    struct Node { size_t leaf, a{}, b{}; bool across{}; int mw{},mh{}; Rect area{}; };
    const bool interactive = seams || !ratios.empty();
    std::vector<Node> tree;
    std::vector<size_t> by_leaf;
    if (interactive) { tree.push_back({0}); by_leaf.resize(windows.size()); }
    bool fits = true;
    for (std::size_t i = 1; i < windows.size(); ++i) {
        const auto old = leaves.front();
        leaves.pop_front();
        auto& first = *placements[old].rect;
        Rect second = first;
        const auto split = [&](bool side_by_side) {
            const int extent = side_by_side ? first.width : first.height;
            const int cross = side_by_side ? first.height : first.width;
            const auto& a = windows[old];
            const auto& b = windows[i];
            const int low = std::max(1, side_by_side ? a.min_width : a.min_height);
            // Subtract rather than add client-provided minimums: either may be INT_MAX.
            const int high = extent - std::max(1, side_by_side ? b.min_width : b.min_height);
            if (low > high || cross < std::max({1, side_by_side ? a.min_height : a.min_width,
                                                   side_by_side ? b.min_height : b.min_width}))
                return false;
            const int cut = std::clamp(extent / 2, low, high);
            if (interactive) {
                size_t idx=by_leaf[old], a=tree.size(), b=a+1;
                tree[idx]={i,a,b,side_by_side};
                tree.push_back({old}); tree.push_back({i}); by_leaf[old]=a; by_leaf[i]=b;
            }
            if (side_by_side) {
                first.width = cut;
                second.x += cut;
                second.width -= cut;
            } else {
                first.height = cut;
                second.y += cut;
                second.height -= cut;
            }
            return true;
        };
        // A 430px-wide client can coexist with a terminal on an 800px display.
        // Adjust the bisector first; if that axis cannot work, try the other one.
        const bool horizontal = first.width >= first.height;
        if (!split(horizontal) && !split(!horizontal)) {
            fits = false;
            break;
        }
        placements[i].rect = second;
        leaves.push_back(old);
        leaves.push_back(i);
    }
    if (fits && interactive) {
        // Child minimums constrain each split, including grandchildren.
        for (auto it=tree.rbegin();it!=tree.rend();++it) {
            auto& n=*it;
            if (!n.b) { n.mw=std::max(1,windows[n.leaf].min_width); n.mh=std::max(1,windows[n.leaf].min_height); }
            else {
                const auto& a=tree[n.a]; const auto& b=tree[n.b];
                // The baseline already fits, so sums cannot exceed the output.
                n.mw=n.across ? a.mw+b.mw : std::max(a.mw,b.mw);
                n.mh=n.across ? std::max(a.mh,b.mh) : a.mh+b.mh;
            }
        }
        tree.front().area=area;
        for (auto& n:tree) {
            if (!n.b) { placements[n.leaf].rect=n.area; continue; }
            auto& a=tree[n.a]; auto& b=tree[n.b];
            const int extent=n.across?n.area.width:n.area.height;
            const int low=n.across?a.mw:a.mh, high=extent-(n.across?b.mw:b.mh);
            auto key=windows[n.leaf].id;
            const auto ratio=ratios.find(key);
            int cut=extent/2;
            if (ratio!=ratios.end() && ratio->second.across==n.across && std::isfinite(ratio->second.fraction))
                cut=static_cast<int>(std::lround(extent*std::clamp(ratio->second.fraction,0.,1.)));
            cut=std::clamp(cut,low,high);
            if (seams) seams->push_back({key,n.area,n.across,cut,low,high});
            a.area=b.area=n.area;
            if (n.across) { a.area.width=cut; b.area.x+=cut; b.area.width-=cut; }
            else { a.area.height=cut; b.area.y+=cut; b.area.height-=cut; }
        }
    }
    if (fits) return placements;

    const auto selected =
        std::find_if(placements.begin(), placements.end(),
                     [active](const Placement &p) { return active && p.id == *active; });
    const auto visible = selected == placements.end() ? placements.begin() : selected;
    for (auto it = placements.begin(); it != placements.end(); ++it) {
        it->rect = it == visible ? std::optional<Rect>{area} : std::nullopt;
    }
    return placements;
}

std::vector<Placement> tile_layout(Size output, PanelReserve panel,
                                   std::span<const WindowSpec> windows,
                                   std::optional<WindowId> active, const SplitRatios& ratios, std::vector<Split>* seams) {
    auto result = calculate_layout(output, panel, windows, active, ratios, seams);
    const Rect area = work_area(output, panel);
    const int top = area.y, bottom = area.y + area.height;
    auto inset = [](int& pos, int& size, int minimum, int before, int after) {
        const int room = std::max(0, size - std::max(1, minimum));
        const int total = std::min(before + after, room);
        pos += total * before / (before + after);
        size -= total;
    };
    for (size_t i = 0; i < result.size(); ++i) {
        if (!result[i].rect) continue;
        Rect& r = *result[i].rect;
        inset(r.x, r.width, windows[i].min_width, r.x == 0 ? 4 : 5,
              r.x + r.width == output.width ? 4 : 5);
        inset(r.y, r.height, windows[i].min_height, r.y == top ? 4 : 5,
              r.y + r.height == bottom ? 4 : 5);
    }
    return result;
}

} // namespace rift
