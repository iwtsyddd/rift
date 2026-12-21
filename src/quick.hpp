#pragma once
#include "widgets.hpp"
#include <array>
#include <functional>
namespace rift::eidos {
using Args = std::vector<std::string>;
using Reply = std::optional<std::string>;
using Query = std::function<Reply(const Args &)>;
enum class Kind { Audio, Music, Network, Bluetooth, Backlight, Battery, Dnd };
inline constexpr std::array<std::string_view, 7> kind_names{"audio",     "music",   "network", "bluetooth",
                                                            "backlight", "battery", "dnd"};
struct CardSpec {
    Kind kind{};
    std::array<std::string, 3> icons{}; // on, off, unknown: local icon basenames
    bool operator==(const CardSpec &) const = default;
};
inline std::vector<CardSpec> default_cards() {
    std::vector<CardSpec> out;
    for (unsigned i = 0; i < kind_names.size(); ++i)
        out.push_back({static_cast<Kind>(i), {}});
    return out;
}
struct Control {
    std::string label;
    Args command;
    bool operator==(const Control &) const = default;
};
struct Card {
    Kind kind;
    std::string title, value;
    Signal state = Signal::Unknown;
    std::vector<Control> buttons{}, outputs{};
    std::shared_ptr<_cairo_surface> image{};
    bool operator==(const Card &) const = default;
};
bool widget_config(std::string_view, const Sample &, std::vector<WidgetSpec> &, std::string &,
                   std::vector<CardSpec> *);
// The query boundary is injectable. Production only executes fixed Linux utilities without a shell.
Reply quick_command(const Args &);
std::optional<Card> quick_read(Kind, const Sample &, const std::string &sys, const Query &);
} // namespace rift::eidos
