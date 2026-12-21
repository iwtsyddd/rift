#pragma once

#include <cstdint>
#include <optional>
#include <map>
#include <span>
#include <vector>

namespace rift {

using WindowId = std::uint64_t;

struct Size {
    std::int32_t width{};
    std::int32_t height{};
};

struct Rect {
    std::int32_t x{};
    std::int32_t y{};
    std::int32_t width{};
    std::int32_t height{};

    bool operator==(const Rect &) const = default;
};

enum class PanelEdge { None, Top, Bottom };

struct PanelReserve {
    PanelEdge edge{PanelEdge::None};
    std::int32_t height{};
};

[[nodiscard]] Rect work_area(Size output, PanelReserve panel);

struct WindowSpec {
    WindowId id;
    std::int32_t min_width{};
    std::int32_t min_height{};
};

struct Placement {
    WindowId id;
    std::optional<Rect> rect;

    bool operator==(const Placement &) const = default;
};

struct Split { WindowId key; Rect area; bool across; int cut; int low,high; };
struct SplitRatio { bool across; double fraction; };
using SplitRatios = std::map<WindowId,SplitRatio>;

// Windows must be in opening order with unique, stable IDs. Returns one
// placement for each input in the same order. Coordinates are output-local
// logical pixels. New windows bisect the next shallowest tile on its long
// axis by preference, independent of focus. Cuts honor both minimum sizes
// and can rotate when only the other direction fits. Visible rectangles are positive and half-open.
// An empty work area hides all windows. If the requested minimums cannot fit
// the normal tiling, only the active window gets the work area (or the first
// when active is missing or stale). A hidden window keeps its ID and no rect.
[[nodiscard]] std::vector<Placement>
calculate_layout(Size output, PanelReserve panel, std::span<const WindowSpec> windows,
                 std::optional<WindowId> active = std::nullopt,
                 const SplitRatios& ratios = {}, std::vector<Split>* seams = nullptr);

// Insets the logical layout cells without sacrificing client minimum sizes.
// Shared edges yield a 10 px gap; exterior edges use 4 px.
[[nodiscard]] std::vector<Placement>
tile_layout(Size output, PanelReserve panel, std::span<const WindowSpec> windows,
            std::optional<WindowId> active = std::nullopt,
                 const SplitRatios& ratios = {}, std::vector<Split>* seams = nullptr);

} // namespace rift
