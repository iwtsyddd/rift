#pragma once
#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <xkbcommon/xkbcommon.h>

namespace rift {
enum class Action { next, previous, terminal, close, reload, launcher, fullscreen, count };
struct Bindings {
    std::array<xkb_keysym_t, static_cast<unsigned>(Action::count)> keys{
        XKB_KEY_j, XKB_KEY_k, XKB_KEY_Return, XKB_KEY_q, XKB_KEY_r, XKB_KEY_space, XKB_KEY_f};
    bool alt = false;
    [[nodiscard]] std::optional<Action> find(xkb_keysym_t sym) const;
};
bool parse_bindings(std::string_view text, Bindings&, std::string& error);
}
