#include "quick_view.hpp"
#include "eidos_draw.hpp"

namespace rift::eidos {
std::optional<QuickView> quick_view(Size size, PanelReserve bar, const Style &style,
                                    const std::vector<Card> &cards, bool ready, std::string_view feedback,
                                    bool outputs, int page, int focus) {
    auto &t = style.launcher;
    const int margin = std::min({t.margin, size.width / 16, size.height / 24}), pad = 10;
    const int w = std::min(400, size.width - 2 * margin), avail = size.height - bar.height - 2 * margin;
    if (w < 170 || avail < 110)
        return {};
    int rows = cards.size();
    const auto audio = std::ranges::find(cards, Kind::Audio, &Card::kind);
    if (outputs)
        rows = audio == cards.end() ? 0 : int(audio->outputs.size());
    const int head = 45, bottom = 29, rh = 48;
    const int cap = std::max(1, (avail - head - bottom) / rh);
    const int pages = std::max(1, (rows + cap - 1) / cap);
    page = std::clamp(page, 0, pages - 1);
    const int visible = std::min(cap, std::max(1, rows - page * cap));
    const int h = std::min(avail, head + bottom + visible * rh);
    const int step = std::min(rh, (h - head - bottom) / visible);
    Rect area{size.width - margin - w,
              bar.edge == PanelEdge::Top ? bar.height + margin : size.height - bar.height - margin - h, w, h};
    draw::Canvas canvas(w, h);
    auto *cr = canvas.cr.get();
    const auto ink = t.foreground.value_or(style.foreground), bg = t.background.value_or(style.background);
    draw::frame(cr, {0, 0, w, h}, std::min(t.radius, 20), std::min(t.border_width, 3), bg, t.border);
    draw::Text small(cr, t.font, 11), title(cr, t.font, 16), normal(cr, t.font, 13);
    small.label("E I D O S", {pad + 2, 3, w - 48, 17}, t.placeholder);
    title.label(outputs ? "Sound output" : "Quick settings", {pad + 1, 17, w - 52, 25}, ink);
    std::vector<Hit> hits;
    auto button = [&](Rect r, std::string_view text, Nav n, Args cmd = {}, Align align = Align::Center) {
        bool sel = focus == int(hits.size());
        draw::frame(cr, r, std::min(6, t.item_radius + 3), sel ? 1 : 0, sel ? t.selected_bg : t.input,
                    sel ? style.border_active : t.border);
        normal.label(text, {r.x + 3, r.y, std::max(0, r.width - 6), r.height}, sel ? t.selected_text : ink,
                     align);
        hits.push_back({r, n, std::move(cmd)});
    };
    button({w - pad - 26, 9, 26, 25}, "×", Nav::Close);
    constexpr std::array glyphs{"♪", "♫", "↔", "ᛒ", "☀", "▣", "◐"};
    if (!rows)
        normal.label(ready ? (outputs ? "No outputs" : "No controls available") : "Reading local status…",
                     {pad, head, w - 2 * pad, step}, t.placeholder);
    for (int i = 0; i < visible && page * cap + i < rows; ++i) {
        int idx = page * cap + i, y = head + i * step;
        if (outputs) {
            const auto &opt = audio->outputs[idx];
            button({pad, y + 3, w - 2 * pad, step - 6}, opt.label, Nav::Run, opt.command, Align::Start);
            continue;
        }
        const auto &c = cards[idx];
        int right = w - pad;
        auto chip = [&](std::string_view text, Nav n, Args command, int width) {
            // Reserve enough room for status labels even on a narrow nested output.
            width = std::min(width, std::max(22, (w - 54) / 6));
            right -= width;
            button({right, y + std::max(0, (step - 26) / 2), width, std::min(step, 26)}, text, n,
                   std::move(command));
            right -= 3;
        };
        if (!c.outputs.empty())
            chip("Out", Nav::Outputs, {}, 37);
        for (auto j = c.buttons.rbegin(); j != c.buttons.rend(); ++j)
            chip(j->label, Nav::Run, j->command, j->label.size() > 4 ? 52 : j->label.size() > 3 ? 47 : 28);
        int x = pad + 1;
        if (w >= 280) {
            draw::box(cr, {x, y + (step - 26) / 2, 26, 26}, 7, t.input);
            if (c.image) {
                cairo_save(cr);
                cairo_translate(cr, x + 4, y + (step - 18) / 2);
                cairo_scale(cr, 18. / cairo_image_surface_get_width(c.image.get()),
                            18. / cairo_image_surface_get_height(c.image.get()));
                cairo_set_source_surface(cr, c.image.get(), 0, 0);
                cairo_paint(cr);
                cairo_restore(cr);
            } else
                normal.label(glyphs[unsigned(c.kind)], {x, y, 26, step},
                             c.state == Signal::On ? style.border_active : t.placeholder, Align::Center);
            x += 33;
        }
        const int half = step / 2;
        normal.label(c.title, {x, y + 1, right - x - 4, half}, ink);
        small.label(c.value, {x, y + half - 1, right - x - 4, half}, t.placeholder);
        if (i + 1 < visible)
            draw::box(cr, {pad, y + step - 1, w - 2 * pad, 1}, 0, (t.border & 0xffffff00u) | 0x48u);
    }
    const int fy = h - bottom;
    if (outputs)
        button({pad, fy + 2, 50, 21}, "Back", Nav::Back);
    else
        small.label(feedback.empty() ? "Local session" : feedback,
                    {pad + 1, fy, pages > 1 ? w - 123 : w - 2 * pad, bottom},
                    feedback.empty() ? t.placeholder : t.error);
    if (pages > 1) {
        int x = w - pad - 94;
        if (page > 0)
            button({x, fy + 2, 25, 21}, "‹", Nav::Prev);
        small.label(std::to_string(page + 1) + "/" + std::to_string(pages), {x + 25, fy, 44, bottom}, ink,
                    Align::Center);
        if (page + 1 < pages)
            button({x + 69, fy + 2, 25, 21}, "›", Nav::Next);
    }
    return QuickView{canvas.finish(), area, std::move(hits), page};
}
} // namespace rift::eidos
