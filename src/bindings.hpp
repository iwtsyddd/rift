#pragma once
#include "workspaces.hpp"
#include <array>
#include <compare>
#include <variant>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
#include <xkbcommon/xkbcommon.h>

namespace rift {
enum class Action { next, previous, terminal, close, reload, launcher, fullscreen, toggle_maximize, quick_settings, toggle_floating, screenshot, screenshot_region, count };
struct WorkspaceCommand {
    std::size_t index;
    bool send;
    bool operator==(const WorkspaceCommand&) const = default;
};
struct Command { std::string_view name; xkb_keysym_t key; std::string_view help; };
// Registry order follows Action; parsing, defaults, and discovery share this table.
inline constexpr std::array base_commands{
    Command{"next", XKB_KEY_j, "Focus next window"},
    Command{"previous", XKB_KEY_k, "Focus previous window"},
    Command{"terminal", XKB_KEY_Return, "Open a native Wayland terminal"},
    Command{"close", XKB_KEY_q, "Ask the focused application to close"},
    Command{"reload", XKB_KEY_r, "Reload bindings and Eidos style"},
    Command{"launcher", XKB_KEY_space, "Open application search"},
    Command{"fullscreen", XKB_KEY_f, "Toggle fullscreen including the panel area"},
    Command{"toggle_maximize", XKB_KEY_m, "Toggle maximized work area with the panel visible"},
    Command{"quick_settings", XKB_KEY_s, "Open Eidos quick settings"},
    Command{"toggle_floating", XKB_KEY_v, "Toggle floating for the focused window"},
    Command{"screenshot", XKB_KEY_Print, "Copy a PNG of the whole Rift output to the clipboard"},
    Command{"screenshot_region", XKB_KEY_s, "Select a rectangle to copy as PNG (Escape cancels)"}
};
static_assert(base_commands.size() == static_cast<unsigned>(Action::count));
// Numeric commands use the same discovery/config registry as ordinary actions.
inline constexpr auto commands = [] {
    std::array<Command, base_commands.size()+2*workspace_count> all{};
    for (std::size_t i=0; i<base_commands.size(); ++i) all[i]=base_commands[i];
    constexpr std::array show{"workspace_1","workspace_2","workspace_3","workspace_4","workspace_5","workspace_6","workspace_7","workspace_8","workspace_9"};
    constexpr std::array send{"send_to_workspace_1","send_to_workspace_2","send_to_workspace_3","send_to_workspace_4","send_to_workspace_5","send_to_workspace_6","send_to_workspace_7","send_to_workspace_8","send_to_workspace_9"};
    static_assert(show.size()==workspace_count && send.size()==workspace_count);
    for (std::size_t i=0; i<workspace_count; ++i) {
        const auto digit=static_cast<xkb_keysym_t>(XKB_KEY_1+i);
        all[base_commands.size()+i]={show[i],digit,"Switch to this workspace"};
        all[base_commands.size()+workspace_count+i]={send[i],digit,"Send the focused window here without following"};
    }
    return all;
}();
// no_mod omits the configured base modifier (Print or a region chord).
// Additional modifiers match exactly; Caps Lock and Num Lock are ignored.
enum ExtraMod : unsigned { shift = 1, ctrl = 2, no_mod = 4 };
struct Chord {
    xkb_keysym_t key;
    unsigned extra{};
    auto operator<=>(const Chord&) const = default;
};
using Argv = std::vector<std::string>;
struct ExecBinding { Chord chord; Argv argv; };
struct Bindings {
    Bindings();
    std::array<std::vector<Chord>, commands.size()> keys;
    bool alt = false;
    bool focus_follows_mouse = true;
    Argv terminal_command{"kitty"};
    std::vector<ExecBinding> custom;
    std::vector<std::string> float_app_ids;
    [[nodiscard]] bool starts_floating(std::string_view app_id) const;
    using Target = std::variant<Action, WorkspaceCommand, const Argv*>;
    [[nodiscard]] Argv terminal_argv() const;
    [[nodiscard]] std::optional<Target> lookup(Chord) const;
};
std::string chord_name(Chord);
std::string quote_command(const Argv&);
bool parse_bindings(std::string_view text, Bindings&, std::string& error);
// Missing file means defaults. A parse/read error leaves the destination unchanged.
bool load_bindings_file(Bindings&, std::string& error);
}
