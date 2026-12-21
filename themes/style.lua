-- Eidos / Graphite. Copy this file to ~/.config/rift/style.lua; press Mod+R.
-- Units: logical pixels unless noted. Every key is optional. Colors accept
-- "#RRGGBB" or "#RRGGBBAA" (last two digits are opacity). Use trusted files.
local ink = "#e9edf2"
return {
    -- keyboard = { repeat_rate = 25, repeat_delay_ms = 400 }, -- 0 Hz disables repeat
    -- Strip: top or bottom. Its entire height is reserved for Eidos.
    edge = "top", height = 28,                  -- height: 18..80
    background = "#171a21", foreground = ink,   -- also the launcher's base palette
    -- Local PNG relative to this style file (or an absolute path); centered cover.
    -- Omit path for a solid fill or omit the table to keep the default black.
    -- "original" (default) keeps every source pixel; "economy" fits within Full HD (rotated for portrait).
    -- wallpaper = { path = "wallpapers/ridge.png", color = "#141a26", quality = "original" },
    panel = {
        font = "Sans Medium", font_size = 13,    -- Pango family/weight; absolute px 8..48
        align = "start",                        -- workspace strip: start | center | end
        padding = 10, radius = 0,               -- horizontal inset 0..96; corners 0..40
        desk_radius = 8, desk_marks = false,    -- underline corners 0..40; optional window dots
        -- desk_accent = "#87abd6",             -- otherwise uses panel foreground
    },

    launcher = {
        show_icons = false,                    -- true: local application icons for visible rows (PNG / optional SVG)
        width = 480, height = 234,              -- requested box: 160..1600 × 100..1000
        anchor = "center", margin = 8,          -- vertical start | center | end; outer inset 0..128
        padding = 10, text_padding = 10,        -- content and label insets 0..40
        input_height = 34, gap = 8,             -- search field 18..96; section spacing 0..32
        row_height = 26, row_gap = 2,           -- selection area 16..96; row spacing 0..24
        radius = 0, item_radius = 0,            -- shell 0..64; field and selection 0..48
        border_width = 1, border = "#515969",   -- shell outline 0..8
        font = "Sans Medium",                   -- Pango description, e.g. "Monospace Bold 13"
        -- background / foreground inherit the root values unless overridden:
        -- background = "#171a21", foreground = ink,
        input = "#101217", input_text = "#ffffff", placeholder = "#afb9c9",
        selected_bg = "#334663", selected_text = "#ffffff", error = "#ffab8b",
        duration_ms = 0, ease = "out-cubic",     -- opening fade 0..1000; 0 = instant
        -- ease: "linear" (constant), "out-cubic" (fast, soft finish), "in-out" (smoothstep)
    },

    -- Window outlines and map/reflow animations (no titlebars or buttons).
    border_width = 2,                           -- inner outline 0..8; 0 hides
    border_active = "#87abd6", border_inactive = "#393f4a",
    open_mode = "fade-scale",                   -- fade | scale | fade-scale
    open_duration_ms = 140, layout_duration_ms = 180, -- 0..1000 each; 0 disables
}
