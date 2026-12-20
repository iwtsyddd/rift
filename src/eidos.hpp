#pragma once
#include "layout.hpp"
#include <cstddef>
#include <cstdint>
#include <vector>

namespace rift::eidos {
struct Style {
    PanelEdge edge = PanelEdge::Top;
    int height = 28;
    std::uint32_t background = 0x171a21ff;
    std::uint32_t foreground = 0xe9edf2ff; // #RRGGBBAA
    bool operator==(const Style&) const = default;
};
constexpr int max_width = 16384, min_height = 18, max_height = 80;
struct Panel {
    int width, height;
    std::vector<std::uint32_t> argb; // Cairo native premultiplied AARRGGBB
};
Panel render(int width, int height, const Style&, std::size_t mapped);
}
