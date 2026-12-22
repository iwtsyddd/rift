-- Rosewood: warm charcoal, peach accents and compact rounded Eidos controls.
-- Opt in with RIFT_STYLE; see docs/style-presets.md. Colors are editable tokens.
local reduced_motion = false
local panel, shell, field = "#241716", "#2b1d1b", "#1e1413"
local paper, muted, peach = "#f4dfdc", "#c5a6a2", "#ffb4a9"
local rule, quiet_outline = "#6b4943", "#49302d"
local rest = {at = 1}

return {
    -- Key repeat: delay in ms; rate per second (0 disables repeat).
    keyboard = { repeat_rate = 25, repeat_delay_ms = 400 },
    edge = "top", height = 48, background = panel, foreground = paper,
    -- A dark wine fill works by itself; for your own red/black PNG add
    -- path = "wallpapers/red.png" inside this table (relative to style.lua).
    wallpaper = {color = "#32141b", quality = "economy"},
    panel = {
        focus_header = true,
        inset_x = 5, inset_y = 4, stroke_width = 1, stroke = "#674741",
        active_ink = "#381c18", desk_underline = false,
        layers = {
            {anchor = "left",   height = 28, radius = 14, fill = "#362624"},
            {anchor = "desks",  height = 28, radius = 14, fill = "#362624"},
            {anchor = "active", height = 22, radius = 11, fill = "#ffb4a9"},
            {anchor = "center", height = 28, radius = 14, fill = "#362624"},
            {anchor = "right",  height = 28, radius = 14, fill = "#362624"},
        },
        font = "Noto Sans Mono Medium", font_size = 13, align = "center",
        padding = 22, radius = 19, desk_accent = peach, desk_radius = 1,
        desk_marks = true,
    },
    launcher = {
        width = 484, height = 315, anchor = "center", margin = 14,
        padding = 15, text_padding = 13, input_height = 40, gap = 10,
        row_height = 30, row_gap = 3, radius = 23, item_radius = 14,
        border_width = 1, border = rule, font = "Sans Medium 12",
        background = shell, foreground = paper, input = field,
        input_text = paper, placeholder = muted,
        selected_bg = peach, selected_text = field, error = "#ffb9b2",
        show_icons = true, duration_ms = reduced_motion and 0 or 140,
        ease = "out-cubic",
    },
    -- Toast cards share Rosewood's palette and round geometry with the launcher.
    notifications = {
        width = 356, margin = 12, visible = 3, gap = 8,
        anchor = "end", edge = "panel", order = "newest",
        low_ms = 3000, normal_ms = 5000, critical_ms = 0,
        appearance = {
            background = shell, foreground = paper, border = rule,
            radius = 19, padding = 12, border_width = 1,
            accent = peach, accent_side = "start", accent_width = 2,
            show_icon = true, icon_size = 36, icon_side = "start", icon_fallback = true,
            show_app = true, show_close = true, close_glyph = "×", close_color = muted,
            title = { font = "Sans Medium", font_size = 14 },
            app = { font = "Sans Medium", font_size = 11, color = muted },
            body = { font = "Sans", font_size = 13, color = paper }, body_lines = 3,
            actions = {
                font = "Sans Medium", font_size = 12, align = "center",
                color = field, background = peach, radius = 12, height = 28, gap = 6,
            },
        },
        low = { accent = quiet_outline },
        critical = { background = "#402624", border = peach, accent_width = 4 },
        enter = { duration_ms = reduced_motion and 0 or 168, offset_x = 18, alpha_from = 0, alpha_to = 1, ease = "out-cubic" },
        exit = { duration_ms = reduced_motion and 0 or 112, offset_x = 18, alpha_from = 1, alpha_to = 0, ease = "in-out" },
    },
    border_width = 1, border_active = peach, border_inactive = quiet_outline,
    animations = reduced_motion and {open = "none", close = "none", retile = "none", focus = "none"} or {
        -- Position and opacity only; client text never scales.
        open = {duration_ms = 168, ease = "out-cubic", keyframes = {
            {at = 0, y = 10, opacity = .52}, rest,
        }},
        -- Respond on the first frame and leave faster than we entered.
        close = {duration_ms = 112, ease = "linear", keyframes = {
            {at = 0}, {at = 1, y = 6, opacity = 0},
        }},
        retile = {preset = "glide", duration_ms = 172, ease = "in-out"},
        -- Highlight focus with color instead of moving a window under the pointer.
        focus = "none",
    },
}
