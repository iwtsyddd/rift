#pragma once
#include <chrono>
#include <optional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

struct _cairo_surface;

namespace rift::eidos {
enum class Signal { On, Off, Unknown };
struct Widget {
    // wifi and bluetooth are drawn as vectors; other icons are literal UTF-8 glyphs.
    std::string icon, text;
    Signal state{Signal::On};
    std::shared_ptr<_cairo_surface> image{};
    bool operator==(const Widget&) const = default;
};
struct Sample {
    Signal wifi = Signal::Unknown, bluetooth = Signal::Unknown;
    int hour{}, minute{};
};
struct WidgetSpec {
    Widget item;
    std::string python, image_name;
    int every = 30;
};
inline constexpr std::string_view default_widgets = "return {'wifi', 'bluetooth'}";
Sample read_status(const std::string& sys_class = "/sys/class");
bool widget_text(std::string_view, std::size_t limit);
bool widget_config(std::string_view, const Sample&, std::vector<WidgetSpec>&, std::string& error);
#ifdef RIFT_ENABLE_PYTHON_WIDGETS
// This interface accepts local trusted code, NOT untrusted third-party plugins.
std::optional<std::string> python_sample(const std::string& source);
#endif
}
