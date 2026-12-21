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
enum class ControlId {
    Decrease,
    Increase,
    Mute,
    Outputs,
    Previous,
    PlayPause,
    Next,
    ToggleDnd,
    ChooseOutput
};
enum class CardLayout { Inline, Stacked };
struct ControlSpec {
    ControlId id;
    std::string label; // empty keeps the native, potentially state-dependent label
};
struct CardSpec {
    Kind kind{};
    std::array<std::string, 3> icons{}; // on, off, unknown: local icon basenames
    std::string title{};
    std::optional<std::vector<ControlSpec>> controls{}; // absent: all native controls in default order
    CardLayout layout = CardLayout::Inline;
    bool show_value = true, show_icon = true;
};
struct QuickStyle {
    std::string title; // empty uses the UI locale’s default title
    int width = 400, row_height = 48;
    bool operator==(const QuickStyle &) const = default;
};
inline std::vector<CardSpec> default_cards() {
    std::vector<CardSpec> out;
    for (unsigned i = 0; i < kind_names.size(); ++i)
        out.push_back({static_cast<Kind>(i)});
    return out;
}
struct Control {
    ControlId id;
    std::string label;
    Args command;
    bool custom_label = false;
    bool operator==(const Control &) const = default;
};
struct Card {
    Kind kind;
    std::string title, value;
    Signal state = Signal::Unknown;
    std::vector<Control> buttons{}, outputs{};
    std::shared_ptr<_cairo_surface> image{};
    CardLayout layout = CardLayout::Inline;
    bool show_value = true, show_icon = true;
    Transport network_transport = Transport::None;
    bool operator==(const Card &) const = default;
};
// The Lua layout only selects controls already made available by the native
// backend.
void present_card(Card &, const CardSpec &);
bool widget_config(std::string_view, const Sample &, std::vector<WidgetSpec> &, std::string &,
                   std::vector<CardSpec> *, QuickStyle * = nullptr);
// The query boundary is injectable. Production only executes fixed Linux
// utilities without a shell.
Reply quick_command(const Args &);
std::optional<Card> quick_read(Kind, const Sample &, const std::string &sys, const Query &);
} // namespace rift::eidos
