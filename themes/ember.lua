-- Eidos / Ember: a warm bottom strip and a rounded top-anchored command card.
local paper, clay, shell = "#fff0d6", "#f2ad78", "#321e26"
return {
    background = "#2b171b", foreground = paper, edge = "bottom", height = 44,
    panel = {font = "Monospace Bold", font_size = 16, align = "end", padding = 24, radius = 12},
    launcher = {
        width = 580, height = 294, anchor = "start", margin = 24, padding = 16,
        font = "Sans Medium 12", input_height = 42, text_padding = 14,
        row_height = 30, row_gap = 4, gap = 10, radius = 22, item_radius = 9,
        border_width = 2, border = "#eaa26f", background = shell, foreground = paper,
        input = "#211520", input_text = paper, placeholder = "#e0bca5",
        selected_bg = clay, selected_text = "#2b171b", error = "#ffb8a6",
        duration_ms = 220, ease = "out-cubic",
    },
    border_active = clay, border_inactive = "#75505a", border_width = 3,
    open_mode = "fade", open_duration_ms = 180, layout_duration_ms = 240,
}
