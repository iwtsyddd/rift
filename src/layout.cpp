#include "layout.hpp"

#include <algorithm>
#include <cstddef>
#include <deque>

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
                                        std::optional<WindowId> active) {
    std::vector<Placement> placements;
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
    for (std::size_t i = 1; i < windows.size(); ++i) {
        const auto old = leaves.front();
        leaves.pop_front();
        auto& first = *placements[old].rect;
        Rect second = first;
        if (first.width >= first.height) {
            first.width /= 2;
            second.x += first.width;
            second.width -= first.width;
        } else {
            first.height /= 2;
            second.y += first.height;
            second.height -= first.height;
        }
        placements[i].rect = second;
        leaves.push_back(old);
        leaves.push_back(i);
    }
    bool fits = true;
    for (std::size_t i = 0; i < windows.size(); ++i) {
        const auto& r = *placements[i].rect;
        if (r.width < std::max(1, windows[i].min_width) ||
            r.height < std::max(1, windows[i].min_height)) {
            fits = false;
            break;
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
                                   std::optional<WindowId> active) {
    auto result = calculate_layout(output, panel, windows, active);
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
