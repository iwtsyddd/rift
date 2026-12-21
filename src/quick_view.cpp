#include "quick_view.hpp"
#include "eidos_icons.hpp"

namespace rift::eidos {
std::optional<QuickView> quick_view(Size size, PanelReserve bar, const Style &style,
                                    const std::vector<Card> &cards, bool ready, std::string_view feedback,
                                    bool outputs, int page, int focus, const QuickStyle &quick, const UiLocale &locale) {
    auto &t = style.launcher;
    const int margin = std::min({t.margin, size.width / 16, size.height / 24}), pad = 10;
    const int w = std::min(quick.width, size.width - 2 * margin),
              avail = size.height - bar.height - 2 * margin;
    if (w < 170 || avail < 110)
        return {};
    int rows = cards.size();
    const auto audio = std::ranges::find(cards, Kind::Audio, &Card::kind);
    if (outputs)
        rows = audio == cards.end() ? 0 : int(audio->outputs.size());
    const int head = 45, bottom = 29, room = avail - head - bottom;
    constexpr int action_row = 28;
    auto row_height = [&](int row) {
        const bool stacked =
            !outputs && cards[row].layout == CardLayout::Stacked && !cards[row].buttons.empty();
        const int base = quick.row_height;
        return std::min(room, base + (stacked && room >= base + action_row ? action_row : 0));
    };
    // Variable-height cards paginate together; a stacked row is never split
    // across pages.
    std::vector<int> starts{0};
    int used = 0;
    for (int i = 0; i < rows; ++i) {
        const int step = row_height(i);
        if (used + step > room) {
            starts.push_back(i);
            used = 0;
        }
        used += step;
    }
    const int pages = starts.size();
    page = std::clamp(page, 0, pages - 1);
    const int first = starts[page], last = page + 1 < pages ? starts[page + 1] : rows;
    int h = head + bottom;
    for (int i = first; i < last; ++i)
        h += row_height(i);
    if (!rows)
        h += std::min(room, quick.row_height);
    Rect area{size.width - margin - w,
              bar.edge == PanelEdge::Top ? bar.height + margin : size.height - bar.height - margin - h, w, h};
    draw::Canvas canvas(w, h);
    auto *cr = canvas.cr.get();
    const auto ink = t.foreground.value_or(style.foreground), bg = t.background.value_or(style.background);
    draw::frame(cr, {0, 0, w, h}, std::min(t.radius, 20), std::min(t.border_width, 3), bg, t.border);
    draw::Text small(cr, t.font, 11), title(cr, t.font, 16), normal(cr, t.font, 13);
    auto tr = [&](UiText id) { return locale.get(id); };
    title.label(outputs ? tr(UiText::SoundOutput)
                        : (quick.title.empty() ? tr(UiText::QuickTitle) : std::string_view(quick.title)),
                {pad + 1, 17, w - 52, 25}, ink);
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
    constexpr std::array symbols{draw::Icon::Speaker, draw::Icon::Music, draw::Icon::Network,
                                 draw::Icon::Bluetooth, draw::Icon::Sun, draw::Icon::Battery, draw::Icon::Moon};
    if (!rows)
        normal.label(ready ? tr(outputs ? UiText::NoOutputs : UiText::NoControls) : tr(UiText::Reading),
                     {pad, head, w - 2 * pad, h - head - bottom}, t.placeholder);
    for (int idx = first, y = head; idx < last; ++idx) {
        const int step = row_height(idx);
        if (outputs) {
            const auto &opt = audio->outputs[idx];
            button({pad, y + 3, w - 2 * pad, step - 6}, opt.label, Nav::Run, opt.command, Align::Start);
            y += step;
            continue;
        }
        const auto &c = cards[idx];
        const bool stacked = step > quick.row_height;
        const int status_height = step - (stacked ? action_row : 0);
        auto chip_width = [&](const Control &control) {
            const int ideal = control.custom_label               ? 100
                              : control.id == ControlId::Outputs ? 37
                              : control.label.size() > 4         ? 52
                              : control.label.size() > 3         ? 47
                                                                 : 28;
            const int count = c.buttons.size();
            // Keep space for status when inline and keep every control on screen at minimum width.
            const int max_chip = stacked ? (w - 2 * pad - 3 * (count - 1)) / count
                                         : std::max(22, (w - 54) / std::max(6, count + 2));
            return std::min(ideal, max_chip);
        };
        int right = w - pad;
        for (const auto &control : c.buttons)
            right -= chip_width(control) + 3;
        int bx = stacked ? pad : right + 3;
        const int by = y + (stacked ? status_height : (status_height - 26) / 2);
        for (const auto &control : c.buttons) {
            const int width = chip_width(control);
            button({bx, by, width, 26}, control.label,
                   control.id == ControlId::Outputs ? Nav::Outputs : Nav::Run, control.command);
            bx += width + 3;
        }
        if (stacked)
            right = w - pad;
        int x = pad + 1;
        if (c.show_icon && w >= 280) {
            draw::box(cr, {x, y + (status_height - 26) / 2, 26, 26}, 7, t.input);
            if (c.image) {
                cairo_save(cr);
                cairo_translate(cr, x + 4, y + (status_height - 18) / 2);
                cairo_scale(cr, 18. / cairo_image_surface_get_width(c.image.get()),
                            18. / cairo_image_surface_get_height(c.image.get()));
                cairo_set_source_surface(cr, c.image.get(), 0, 0);
                cairo_paint(cr);
                cairo_restore(cr);
            } else {
                const auto color = draw::subdued(ink,c.state==Signal::On ? 100 : c.state==Signal::Off ? 68 : 48);
                draw::icon(cr,c.kind == Kind::Network ? draw::icon_named(network_icon(c.network_transport))
                                                     : symbols[unsigned(c.kind)],
                           x+5,y+(status_height-16)/2,16,c.state,color);
            }
            x += 33;
        }
        const int half = status_height / 2;
        if (c.show_value) {
            normal.label(c.title, {x, y + 1, right - x - 4, half}, ink);
            small.label(c.value, {x, y + half - 1, right - x - 4, half}, t.placeholder);
        } else
            normal.label(c.title, {x, y, right - x - 4, status_height}, ink);
        if (idx + 1 < last)
            draw::box(cr, {pad, y + step - 1, w - 2 * pad, 1}, 0, (t.border & 0xffffff00u) | 0x48u);
        y += step;
    }
    const int fy = h - bottom;
    if (outputs)
        button({pad, fy + 2, 50, 21}, tr(UiText::Back), Nav::Back);
    else
        small.label(feedback.empty() ? tr(UiText::LocalSession) : feedback,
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
