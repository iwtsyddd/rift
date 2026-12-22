#pragma once
#include "layout.hpp"
#include "key_repeat.hpp"
#include "widgets.hpp"
#include "wallpaper_style.hpp"
#include "workspaces.hpp"
#include "motion.hpp"
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace rift::eidos {
enum class OpenMode { Fade, Scale, FadeScale };
enum class Align { Start, Center, End };
enum class Ease { Linear, OutCubic, InOut };
// Declarative paint nodes, decoded on style reload, never executed per frame.
enum class PanelAnchor { Bar, Left, Center, Right, Desks, Active };
struct PanelLayer {
    PanelAnchor anchor = PanelAnchor::Bar;
    Align align = Align::Center;
    int x = 0, y = 0, width = 0, height = 0, radius = 0, stroke_width = 0;
    std::uint32_t fill = 0, stroke = 0;
    bool ellipse = false;
    bool operator==(const PanelLayer&) const = default;
};
struct PanelStyle {
    int inset_x = 0, inset_y = 0, stroke_width = 0;
    std::uint32_t stroke = 0;
    std::optional<std::uint32_t> active_ink;
    std::vector<PanelLayer> layers;
    std::string font = "Sans Medium";
    int font_size = 13, padding = 10, radius = 0;
    Align align = Align::Start;
    int desk_radius = 8;
    bool desk_marks = false, desk_underline = true;
    bool focus_header = false;
    std::optional<std::uint32_t> desk_accent;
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
struct ToastStyle {
    int width=340, margin=10, visible=3;
    Align anchor=Align::End;
    std::optional<std::uint32_t> background, foreground;
    bool operator==(const ToastStyle&) const = default;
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
    KeyRepeatSettings keyboard;
    WallpaperStyle wallpaper;
    PanelStyle panel;
    LauncherStyle launcher;
    ToastStyle notifications;
    bool operator==(const Style&) const = default;
};
constexpr int max_width = 16384, min_height = 18, max_height = 80;
struct Panel {
    int width, height;
    std::vector<std::uint32_t> argb; // Cairo native premultiplied AARRGGBB
};
struct DeskState {
    std::size_t active{}; // Zero-based throughout; only labels are one-based.
    std::array<std::size_t,workspace_count> mapped{};
    bool operator==(const DeskState&) const = default;
};
struct PanelTargets {
    int status_left{};
    std::vector<std::pair<Rect,std::string>> tray;
    std::array<Rect,2> extra_widgets{}; // actual left and center strip hit regions
    bool status_at(double x,double y) const {
        if (x>=status_left) return true;
        for (auto r:extra_widgets)
            if (x>=r.x && x<r.x+r.width && y>=r.y && y<r.y+r.height) return true;
        return false;
    }
    std::array<Rect,workspace_count> desks{}; // keyed by the action's destination
    std::optional<std::size_t> desk_at(double x,double y) const {
        for (std::size_t i=0;i<desks.size();++i) {
            const auto& r=desks[i];
            if (x>=r.x && y>=r.y && x<r.x+r.width && y<r.y+r.height) return i;
        }
        return {};
    }
};
// Only for display. Titles are client-supplied, bounded, and never written to logs.
std::string panel_title(std::string_view);
Panel render(int width, int height, const Style&, const DeskState& = {},
             const std::vector<Widget>& widgets = {}, PanelTargets* targets = nullptr,
             std::string_view keyboard_layout = {}, std::string_view focused_title = {});
}
