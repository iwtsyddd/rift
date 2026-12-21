-- Meniscus / Liquid Glass. No client texture is sampled. Mod+R reloads all tokens.
local reduced_motion = false
local opaque_controls = false
local ice, ink = "#edfbff", "#0c2934"
local resting = {at=1}
return {
    edge="bottom", height=36, background=opaque_controls and "#1c303c" or "#273e49cb",
    foreground=ice,
    panel={font="Sans Medium", font_size=13, align="center", padding=20, radius=18},
    launcher={
        width=468, height=302, anchor="end", margin=16, padding=16,
        radius=34, item_radius=19, text_padding=17, input_height=44,
        gap=9, row_height=34, row_gap=3, font="Sans Medium 12", show_icons=true,
        -- Dark tint gives white type a stable floor even over a white document.
        background=opaque_controls and "#152c38" or "#102735c4", foreground=ice,
        border_width=2, border="#b5ecf1b3",
        input=opaque_controls and "#304653" or "#445d6a80",
        input_text="#ffffff", placeholder="#e0f1f5",
        selected_bg="#bae6e6", selected_text=ink, error="#ffd5ba",
        duration_ms=reduced_motion and 0 or 225, ease="in-out",
    },
    border_width=2, border_active="#9bdbde", border_inactive="#45606c",
    effect=not reduced_motion and "effects/meniscus.frag" or nil,
    animations=reduced_motion and {open="none",close="none",focus="none",retile="none"} or {
        -- Rise, slightly overshoot, settle. No continuous wobble or idle redraw.
        open={duration_ms=325,keyframes={
            {at=0,y=28,scale=.925,opacity=.26},
            {at=.64,y=-3,scale=1.006,ease="out-cubic"}, resting,
        }},
        close={duration_ms=176,keyframes={
            {at=0},{at=.34,y=1,scale=.992,opacity=.97,ease="in-out"},
            {at=1,y=18,scale=.94,opacity=0,ease="in-cubic"},
        }},
        retile={duration_ms=260,keyframes={
            {at=0,progress=0}, {at=.70,progress=.91,scale=.995,ease="in-out"}, resting,
        }},
        focus={duration_ms=212,keyframes={
            {at=0,scale=.994},{at=.62,scale=1.002,ease="out-cubic"},resting,
        }},
    },
}
