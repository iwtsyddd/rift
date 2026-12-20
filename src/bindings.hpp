#pragma once
#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
#include <xkbcommon/xkbcommon.h>

namespace rift {
enum class Action { next, previous, terminal, close, reload, launcher, fullscreen, toggle_maximize, count };
struct Command { std::string_view name; xkb_keysym_t key; std::string_view help; };
// Registry order follows Action; parsing, defaults, and discovery share this table.
inline constexpr std::array commands{
    Command{"next", XKB_KEY_j, "Focus next window"},
    Command{"previous", XKB_KEY_k, "Focus previous window"},
    Command{"terminal", XKB_KEY_Return, "Open a native Wayland terminal"},
    Command{"close", XKB_KEY_q, "Ask the focused application to close"},
    Command{"reload", XKB_KEY_r, "Reload bindings and Eidos style"},
    Command{"launcher", XKB_KEY_space, "Open application search"},
    Command{"fullscreen", XKB_KEY_f, "Toggle fullscreen including the panel area"},
    Command{"toggle_maximize", XKB_KEY_m, "Toggle maximized work area with the panel visible"}
};
static_assert(commands.size() == static_cast<unsigned>(Action::count));
struct Bindings {
    Bindings();
    std::array<std::vector<xkb_keysym_t>, commands.size()> keys;
    bool alt = false;
    [[nodiscard]] std::optional<Action> find(xkb_keysym_t sym) const;
};
bool parse_bindings(std::string_view text, Bindings&, std::string& error);
// Missing file means defaults. A parse/read error leaves the destination unchanged.
bool load_bindings_file(Bindings&, std::string& error);
}
