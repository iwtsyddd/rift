#pragma once
#include <array>
#include <compare>
#include <variant>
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
// Chords always include the configured base modifier. Additional modifiers
// match exactly; Caps Lock and Num Lock are ignored.
enum ExtraMod : unsigned { shift = 1, ctrl = 2 };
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
    using Target = std::variant<Action, const Argv*>;
    [[nodiscard]] Argv terminal_argv() const;
    [[nodiscard]] std::optional<Target> lookup(Chord) const;
};
std::string chord_name(Chord);
std::string quote_command(const Argv&);
bool parse_bindings(std::string_view text, Bindings&, std::string& error);
// Missing file means defaults. A parse/read error leaves the destination unchanged.
bool load_bindings_file(Bindings&, std::string& error);
}
