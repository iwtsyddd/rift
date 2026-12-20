#include "eidos.hpp"

#include <pango/pangocairo.h>

#include <algorithm>
#include <cstring>
#include <memory>
#include <stdexcept>

namespace rift::eidos {
namespace {

constexpr int margin = 6;
constexpr int gap = 6;
constexpr int tab_min = 64;
constexpr int tab_max = 184;

void color(cairo_t* cr, unsigned rgb) {
    cairo_set_source_rgb(cr, ((rgb >> 16) & 255) / 255., ((rgb >> 8) & 255) / 255.,
                         (rgb & 255) / 255.);
}

void draw_tab(cairo_t* cr, PangoLayout* layout, const Rect& rect, const Window& w, bool active) {
    color(cr, active ? 0x385b82 : 0x20242d);
    cairo_rectangle(cr, rect.x, rect.y, rect.width, rect.height);
    cairo_fill(cr);

    const int text_width = rect.width - 16;
    const auto label = w.title.empty() ? w.app_id : w.title;
    if (text_width <= 0 || label.empty()) return;
    // Bound shaping cost independently of client-provided title length. Also
    // tolerate malformed/truncated UTF-8 rather than poisoning the text layout.
    std::unique_ptr<gchar, decltype(&g_free)> valid{
        g_utf8_make_valid(label.data(), std::min<std::size_t>(1024, label.size())), g_free};
    pango_layout_set_text(layout, valid.get(), -1);
    pango_layout_set_width(layout, text_width * PANGO_SCALE);
    int h{};
    pango_layout_get_pixel_size(layout, nullptr, &h);
    cairo_save(cr);
    cairo_rectangle(cr, rect.x + 8, rect.y, text_width, rect.height);
    cairo_clip(cr);
    cairo_move_to(cr, rect.x + 8, rect.y + (rect.height - h) / 2);
    color(cr, active ? 0xffffff : 0xc5cbd6);
    pango_cairo_show_layout(cr, layout);
    cairo_restore(cr);
}

void check(cairo_status_t status) {
    if (status != CAIRO_STATUS_SUCCESS)
        throw std::runtime_error(cairo_status_to_string(status));
}

} // namespace

Panel render_panel(int width, std::span<const Window> windows, std::optional<WindowId> focused) {
    if (width < 0 || width > max_panel_width)
        throw std::invalid_argument("Eidos panel width out of range");
    if (width == 0) return {0, 0, 0, {}, {}};

    Panel out{width, panel_height, width * 4, {}, {}};
    out.rgba.resize(static_cast<std::size_t>(out.stride) * out.height);
    std::unique_ptr<cairo_surface_t, decltype(&cairo_surface_destroy)> surface{
        cairo_image_surface_create(CAIRO_FORMAT_RGB24, width, panel_height), cairo_surface_destroy};
    check(cairo_surface_status(surface.get()));
    std::unique_ptr<cairo_t, decltype(&cairo_destroy)> cr{cairo_create(surface.get()), cairo_destroy};
    check(cairo_status(cr.get()));
    color(cr.get(), 0x171a21);
    cairo_paint(cr.get());

    const int inner = std::max(0, width - 2 * margin);
    const int slots = inner == 0 ? 0 : std::max(1, (inner + gap) / (tab_min + gap));
    const auto count = static_cast<int>(std::min<std::size_t>(slots, windows.size()));
    if (count > 0) {
        const auto visible = windows.first(count);
        auto last = &visible.back();
        if (focused && windows.size() > visible.size()) {
            const auto overflow = windows.subspan(count);
            const auto it = std::ranges::find(overflow, *focused, &Window::id);
            if (it != overflow.end()) last = &*it;
        }

        std::unique_ptr<PangoLayout, decltype(&g_object_unref)> layout{
            pango_cairo_create_layout(cr.get()), g_object_unref};
        std::unique_ptr<PangoFontDescription, decltype(&pango_font_description_free)> font{
            pango_font_description_from_string("Sans Medium"), pango_font_description_free};
        pango_font_description_set_absolute_size(font.get(), 13 * PANGO_SCALE);
        pango_layout_set_font_description(layout.get(), font.get());
        pango_layout_set_single_paragraph_mode(layout.get(), TRUE);
        pango_layout_set_ellipsize(layout.get(), PANGO_ELLIPSIZE_END);
        const int room = inner - (count - 1) * gap;
        int x = margin;
        for (int i = 0; i < count; ++i) {
            const Window& w = i + 1 == count ? *last : visible[i];
            const int tab_width = std::min(tab_max, room / count + (i < room % count));
            const Rect rect{x, 4, tab_width, panel_height - 8};
            out.tabs.push_back({w.id, rect});
            draw_tab(cr.get(), layout.get(), rect, w, focused == w.id);
            x += tab_width + gap;
        }
    }

    check(cairo_status(cr.get()));
    cairo_surface_flush(surface.get());
    check(cairo_surface_status(surface.get()));
    const auto* data = cairo_image_surface_get_data(surface.get());
    const int stride = cairo_image_surface_get_stride(surface.get());
    // Cairo RGB24 stores native-endian 0x00RRGGBB in 32 bits (unused high
    // byte). Explicit conversion keeps the upload contract architecture-neutral.
    for (int y = 0; y < out.height; ++y) {
        for (int x = 0; x < width; ++x) {
            std::uint32_t rgb;
            std::memcpy(&rgb, data + y * stride + x * 4, sizeof(rgb));
            auto* p = out.rgba.data() + y * out.stride + x * 4;
            p[0] = static_cast<std::uint8_t>(rgb >> 16);
            p[1] = static_cast<std::uint8_t>(rgb >> 8);
            p[2] = static_cast<std::uint8_t>(rgb);
            p[3] = 255;
        }
    }
    return out;
}

} // namespace rift::eidos
