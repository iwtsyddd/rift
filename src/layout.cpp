#include "layout.hpp"

#include <algorithm>
#include <cstddef>

namespace rift {

std::vector<Placement> calculate_layout(Size output, PanelReserve panel,
                                        std::span<const WindowSpec> windows,
                                        std::optional<WindowId> active) {
    std::vector<Placement> placements;
    placements.reserve(windows.size());
    for (const WindowSpec &window : windows) {
        placements.push_back({window.id, std::nullopt});
    }

    const auto width = std::max<std::int32_t>(0, output.width);
    const auto height = std::max<std::int32_t>(0, output.height);
    const auto reserve =
        panel.edge == PanelEdge::None ? 0 : std::clamp<std::int32_t>(panel.height, 0, height);
    const Rect area{0, panel.edge == PanelEdge::Top ? reserve : 0, width, height - reserve};
    if (windows.empty() || area.width == 0 || area.height == 0) {
        return placements;
    }
    if (windows.size() == 1) {
        placements.front().rect = area;
        return placements;
    }

    const auto left_width = area.width / 2;
    const auto stack_count = windows.size() - 1;
    // At least one pixel per column and per row must fit. Check before
    // narrowing the count for the signed geometry arithmetic.
    if (left_width > 0 && stack_count <= static_cast<std::size_t>(area.height)) {
        const auto row_height = area.height / static_cast<std::int32_t>(stack_count);
        auto y = area.y;
        for (std::size_t i = 0; i < windows.size(); ++i) {
            Rect tile{area.x, area.y, left_width, area.height};
            if (i != 0) {
                const auto tile_height = i == stack_count ? area.height - (y - area.y) : row_height;
                tile = {left_width, y, area.width - left_width, tile_height};
                y += tile_height;
            }
            if (tile.width < windows[i].min_width || tile.height < windows[i].min_height) {
                break;
            }
            placements[i].rect = tile;
        }
        if (placements.back().rect) {
            return placements;
        }
    }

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
    const int reserved = std::clamp(panel.height, 0, std::max(0, output.height));
    const int top = panel.edge == PanelEdge::Top ? reserved : 0;
    const int bottom = output.height - (panel.edge == PanelEdge::Bottom ? reserved : 0);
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
