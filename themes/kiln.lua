-- Kiln / Material. Keep effects/ beside this file; reload with Mod+R.
local reduced_motion = false
local paper, clay, ink = "#fff4df", "#ecb694", "#40291f"
local resting = {at=1}
return {
    edge="top", height=40, background="#f3d9ba", foreground=ink,
    panel={font="Sans Bold", font_size=14, align="start", padding=24, radius=8},
    launcher={
        width=540, height=316, anchor="start", margin=22, padding=18,
        radius=26, item_radius=18, text_padding=16, input_height=46,
        gap=10, row_height=34, row_gap=4, font="Sans Medium 12", show_icons=true,
        background=paper, foreground=ink, border_width=1, border="#bc997e",
        input="#f1dfc8", input_text=ink, placeholder="#664c3c",
        selected_bg="#914327", selected_text="#fff8eb", error="#912c27",
        duration_ms=reduced_motion and 0 or 165, ease="out-cubic",
    },
    border_width=3, border_active=clay, border_inactive="#735e52",
    effect=not reduced_motion and "effects/kiln.frag" or nil,
    animations=reduced_motion and {open="none",close="none",focus="none",retile="none"} or {
        -- The card lands without bouncing. Exit is faster than entry.
        open={duration_ms=228, keyframes={
            {at=0,y=24,scale=.94,opacity=.22},
            {at=.72,y=2,scale=.997,opacity=1,ease="out-cubic"}, resting,
        }},
        close={duration_ms=126, keyframes={
            {at=0}, {at=1,y=12,scale=.97,opacity=0,ease="in-cubic"},
        }},
        retile={preset="glide",duration_ms=210,ease="in-out"},
        -- A pressed surface settles back; the old window never flashes.
        focus={duration_ms=150, keyframes={{at=0,scale=.992},resting}},
    },
}
