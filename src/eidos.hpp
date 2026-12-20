#pragma once

#include "layout.hpp"

#include <optional>
#include <span>
#include <string_view>

namespace rift::eidos {

inline constexpr int panel_height = 32;
inline constexpr int max_panel_width = 16384;

// Views into one compositor snapshot, only borrowed during render_panel().
// IDs are unique, stable for each window's lifetime, and in opening order.
struct Window {
    WindowId id;
    std::string_view title;
    std::string_view app_id;
};

struct Tab {
    WindowId id;
    Rect rect; // Panel-local, half-open, in logical pixels (1:1 with this image).
    bool operator==(const Tab&) const = default;
};

struct Panel {
    int width;
    int height;
    int stride; // Bytes per row: width * 4, with row zero at the top.
    // R,G,B,A bytes in increasing address order on every CPU. All pixels opaque.
    std::vector<std::uint8_t> rgba;
    std::vector<Tab> tabs;
};

// Just the strip, never the whole output. Zero width returns an empty panel.
// Negative width or width > max_panel_width throws std::invalid_argument.
// If tabs overflow, keep a readable prefix and reserve its last slot for the
// focused window when necessary. Only painted tabs have a hit rectangle.
[[nodiscard]] Panel render_panel(int width, std::span<const Window> windows,
                                 std::optional<WindowId> focused = std::nullopt);

} // namespace rift::eidos
