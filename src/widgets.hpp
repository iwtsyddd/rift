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
enum class WidgetZone { Left, Center, Right };
struct Widget {
    // Built-in symbolic names draw vectors; unrecognized names remain literal UTF-8.
    std::string icon, text;
    Signal state{Signal::On};
    std::shared_ptr<_cairo_surface> image{};
    WidgetZone zone{WidgetZone::Right};
    std::string tray_id{}; // server-issued identity; never a shell action
    bool operator==(const Widget&) const = default;
};
enum class Transport { None, Ethernet, Wifi, Other };
struct NetworkStatus {
    Signal state{Signal::Unknown};
    Transport transport{Transport::None};
    std::string interface;
};
inline constexpr std::string_view network_icon(Transport transport) {
    switch (transport) {
    case Transport::Ethernet: return "ethernet";
    case Transport::Wifi: return "wifi";
    default: return "network";
    }
}
inline constexpr const char* transport_name(Transport transport) {
    switch (transport) {
    case Transport::Ethernet: return "ethernet";
    case Transport::Wifi: return "wifi";
    case Transport::Other: return "other";
    default: return "none";
    }
}
struct Sample {
    Signal wifi = Signal::Unknown, bluetooth = Signal::Unknown;
    int hour{}, minute{};
    NetworkStatus network;
};
struct WidgetSpec {
    Widget item;
    std::string python, image_name;
    int every = 30;
};
inline constexpr std::string_view default_widgets = "return {'network', 'bluetooth'}";
Sample read_status(const std::string& sys_class = "/sys/class",
                   const std::string& proc_net = {});
bool widget_text(std::string_view, std::size_t limit);
bool widget_config(std::string_view, const Sample&, std::vector<WidgetSpec>&, std::string& error);
#ifdef RIFT_ENABLE_PYTHON_WIDGETS
// This interface accepts local trusted code, NOT untrusted third-party plugins.
std::optional<std::string> python_sample(const std::string& source);
#endif
}
