#pragma once
#include "layout.hpp"
#include "widgets.hpp"
#include "motion.hpp"
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace rift::eidos {
enum class OpenMode { Fade, Scale, FadeScale };
enum class Align { Start, Center, End };
enum class Ease { Linear, OutCubic, InOut };
struct PanelStyle {
    std::string font = "Sans Medium";
    int font_size = 13, padding = 10, radius = 0;
    Align align = Align::Start;
    bool operator==(const PanelStyle&) const = default;
};
struct LauncherStyle {
    std::string font = "Sans Medium";
    int width = 480, height = 234, padding = 10, text_padding = 10;
    int row_height = 26, row_gap = 2, input_height = 34, gap = 8;
    int radius = 0, item_radius = 0, border_width = 1, margin = 8;
    Align anchor = Align::Center;
    std::optional<std::uint32_t> background, foreground;
    std::uint32_t border = 0x515969ff, input = 0x101217ff, placeholder = 0xafb9c9ff;
    std::uint32_t input_text = 0xffffffff, selected_bg = 0x334663ff;
    std::uint32_t selected_text = 0xffffffff, error = 0xffab8bff;
    bool show_icons = false;
    int duration_ms = 0;
    Ease ease = Ease::OutCubic;
    bool operator==(const LauncherStyle&) const = default;
};
struct Style {
    PanelEdge edge = PanelEdge::Top;
    int height = 28;
    std::uint32_t background = 0x171a21ff;
    std::uint32_t foreground = 0xe9edf2ff; // #RRGGBBAA
    int border_width = 2, open_duration_ms = 140, layout_duration_ms = 180;
    OpenMode open_mode = OpenMode::FadeScale;
    std::uint32_t border_active = 0x87abd6ff, border_inactive = 0x393f4aff;
    motion::Settings animations;
    std::string effect; // optional local GLSL file relative to style.lua
    PanelStyle panel;
    LauncherStyle launcher;
    bool operator==(const Style&) const = default;
};
constexpr int max_width = 16384, min_height = 18, max_height = 80;
struct Panel {
    int width, height;
    std::vector<std::uint32_t> argb; // Cairo native premultiplied AARRGGBB
};
Panel render(int width, int height, const Style&, std::size_t mapped,
             const std::vector<Widget>& widgets = {}, std::size_t workspace = 1, int* status_left = nullptr);
}
