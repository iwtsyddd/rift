#pragma once
#include "layout.hpp"
#include "key_repeat.hpp"
#include "widgets.hpp"
#include "wallpaper_style.hpp"
#include "workspaces.hpp"
#include "motion.hpp"
#include <algorithm>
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
enum class ToastEdge { Panel, Top, Bottom };

struct ToastAnimation {
    int duration_ms=0, offset_x=0, offset_y=0;
    double alpha_from=0., alpha_to=1.;
    Ease ease=Ease::OutCubic;
    bool operator==(const ToastAnimation&) const = default;
};
struct ToastTextStyle {
    std::string font;
    int font_size=13;
    std::uint32_t color{};
    Align align=Align::Start;
    bool operator==(const ToastTextStyle&) const = default;
};
struct ToastActionStyle {
    std::string font;
    int font_size=13;
    std::uint32_t color{}, background{};
    Align align=Align::Start;
    int radius=0,gap=2,height=20;
    bool operator==(const ToastActionStyle&) const = default;
};
// Paint-only decorations clipped to the notification card; never interactive.
struct ToastLayer {
    int width=0,height=0,x=0,y=0,radius=0;
    std::uint32_t fill=0;
    Align align=Align::Center,valign=Align::Center;
    bool operator==(const ToastLayer&) const = default;
};
struct ToastVisual {
    std::uint32_t background{},foreground{},border{},accent{},close_color{};
    int padding=10,radius=0,border_width=1,accent_width=0,body_lines=1,icon_size=32;
    Align accent_side=Align::Start,icon_side=Align::Start;
    bool show_app=false,show_icon=true,icon_fallback=false,show_close=true;
    std::string close_glyph="×";
    ToastTextStyle title,body,app;
    ToastActionStyle actions;
    std::vector<ToastLayer> layers;
    bool operator==(const ToastVisual&) const = default;
};
// An omitted override inherits the preceding style, not a hardcoded theme.
// Nested patches are independent of Lua table iteration order.
struct ToastTextPatch {
    std::optional<std::string> font;
    std::optional<int> font_size;
    std::optional<std::uint32_t> color;
    std::optional<Align> align;
    bool operator==(const ToastTextPatch&) const = default;
    template<class T> void apply(T& t) const {
        if(font)t.font=*font;
        if(font_size)t.font_size=*font_size;
        if(color)t.color=*color;
        if(align)t.align=*align;
    }
};
struct ToastActionPatch : ToastTextPatch {
    std::optional<std::uint32_t> background;
    std::optional<int> radius,gap,height;
    bool operator==(const ToastActionPatch&) const = default;
    void apply(ToastActionStyle& t) const {
        ToastTextPatch::apply(t);
        if(background)t.background=*background;
        if(radius)t.radius=*radius;
        if(gap)t.gap=*gap;
        if(height)t.height=*height;
    }
};
struct ToastPatch {
    std::optional<std::uint32_t> background,foreground,border,accent,close_color;
    std::optional<int> padding,radius,border_width,accent_width,body_lines,icon_size;
    std::optional<Align> accent_side,icon_side;
    std::optional<bool> show_app,show_icon,icon_fallback,show_close;
    std::optional<std::string> close_glyph;
    ToastTextPatch title,body,app;
    ToastActionPatch actions;
    std::optional<std::vector<ToastLayer>> layers;
    bool operator==(const ToastPatch&) const = default;
    void apply(ToastVisual& t) const {
        if(background)t.background=*background;
        // Foreground changes apply to text only when no specific color has
        // been declared. Resolution of this inheritance is handled below.
        if(foreground)t.foreground=*foreground;
        if(border)t.border=*border;
        if(accent)t.accent=*accent;
        if(close_color)t.close_color=*close_color;
        if(padding)t.padding=*padding;
        if(radius)t.radius=*radius;
        if(border_width)t.border_width=*border_width;
        if(accent_width)t.accent_width=*accent_width;
        if(body_lines)t.body_lines=*body_lines;
        if(icon_size)t.icon_size=*icon_size;
        if(accent_side)t.accent_side=*accent_side;
        if(icon_side)t.icon_side=*icon_side;
        if(show_app)t.show_app=*show_app;
        if(show_icon)t.show_icon=*show_icon;
        if(icon_fallback)t.icon_fallback=*icon_fallback;
        if(show_close)t.show_close=*show_close;
        if(close_glyph)t.close_glyph=*close_glyph;
        if(layers)t.layers=*layers;
        title.apply(t.title);body.apply(t.body);app.apply(t.app);actions.apply(t.actions);
    }
};
struct ToastStyle {
    int width=340, margin=10, visible=3, gap=0;
    Align anchor=Align::End;
    ToastEdge edge=ToastEdge::Panel;
    bool newest_first=true;
    std::optional<std::uint32_t> background, foreground;
    ToastPatch appearance,low,normal,critical;
    int low_ms=5000,normal_ms=5000,critical_ms=0;
    ToastAnimation enter,exit{0,0,0,1.,0.,Ease::OutCubic};
    bool operator==(const ToastStyle&) const = default;
};
struct TrayMenuStyle {
    std::optional<std::uint32_t> hover, separator, disabled;
    int row_radius=7, separator_height=9, separator_width=1, inset=4;
    bool operator==(const TrayMenuStyle&) const = default;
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
    TrayMenuStyle tray_menu;
    ToastVisual toast_visual(int urgency) const {
        const auto& t=notifications;
        const auto& patch=urgency==0?t.low:urgency==2?t.critical:t.normal;
        ToastVisual result;
        result.background=t.background.value_or(background);
        result.foreground=t.foreground.value_or(foreground);
        result.border=border_inactive;result.accent=border_active;
        result.padding=std::clamp(panel.padding,4,16);
        result.radius=panel.radius;
        const auto fg=patch.foreground.value_or(t.appearance.foreground.value_or(result.foreground));
        result.title=result.body=result.app={panel.font,panel.font_size,fg,Align::Start};
        result.close_color=fg;
        result.actions={panel.font,panel.font_size,border_active,0,Align::Start,0,2,
                        std::clamp(panel.font_size+7,17,46)};
        t.appearance.apply(result);
        patch.apply(result);
        return result;
    }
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
