-- Floating outline with islands attached to live widget/desk bounds.
return {
    edge = "top", height = 48, background = "#17232b", foreground = "#e0edf3",
    panel = {
        focus_header = true, radius = 19, padding = 22, font_size = 13,
        inset_x = 5, inset_y = 4, stroke_width = 1, stroke = "#496874",
        active_ink = "#182833", desk_underline = false,
        layers = {
            {anchor = "left",   height = 28, radius = 14, fill = "#25343d"},
            {anchor = "desks",  height = 28, radius = 14, fill = "#25343d"},
            {anchor = "active", height = 22, radius = 11, fill = "#99d6df"},
            {anchor = "center", height = 28, radius = 14, fill = "#25343d"},
            {anchor = "right",  height = 28, radius = 14, fill = "#25343d"},
        },
    },
}
