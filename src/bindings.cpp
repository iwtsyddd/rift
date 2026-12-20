#include "bindings.hpp"
#include <algorithm>
#include <xkbcommon/xkbcommon-keysyms.h>

namespace rift {
namespace {
constexpr std::array commands{"next", "previous", "terminal", "close", "reload", "launcher", "fullscreen"};
std::string_view trim(std::string_view s) {
    auto first = s.find_first_not_of(" \t\r");
    if (first == s.npos) return {};
    return s.substr(first, s.find_last_not_of(" \t\r") - first + 1);
}
}
std::optional<Action> Bindings::find(xkb_keysym_t sym) const {
    auto it = std::ranges::find(keys, xkb_keysym_to_lower(sym));
    if (it == keys.end()) return {};
    return static_cast<Action>(it - keys.begin());
}
bool parse_bindings(std::string_view text, Bindings& out, std::string& error) {
    Bindings candidate;
    std::array<bool, commands.size()> seen{};
    bool modifier_seen = false;
    for (unsigned line = 1; !text.empty(); ++line) {
        const auto n = text.find('\n');
        const auto entry = trim(text.substr(0,n));
        text.remove_prefix(n == text.npos ? text.size() : n+1);
        if (entry.empty() || entry.front()=='#') continue;
        auto invalid = [&](const char* reason) {
            error = "line " + std::to_string(line) + ": " + reason;
            return false;
        };
        auto eq = entry.find('=');
        if (eq == entry.npos) return invalid("expected name = value");
        const auto name = trim(entry.substr(0,eq)), value = trim(entry.substr(eq+1));
        if (name == "modifier") {
            if (modifier_seen) return invalid("duplicate modifier");
            modifier_seen = true;
            if (value != "super" && value != "alt") return invalid("modifier must be super or alt");
            candidate.alt = value == "alt";
            continue;
        }
        auto it = std::ranges::find(commands, name);
        if (it == commands.end()) return invalid("unknown command");
        auto index = static_cast<std::size_t>(it - commands.begin());
        if (seen[index]) return invalid("duplicate command");
        seen[index] = true;
        if (!value.starts_with("Mod+") || value.size() < 5 || value.size() > 68 ||
            value.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_",4) != value.npos)
            return invalid("expected Mod+ followed by a single XKB key name");
        const auto key = xkb_keysym_to_lower(xkb_keysym_from_name(std::string(value.substr(4)).c_str(), XKB_KEYSYM_CASE_INSENSITIVE));
        // Printable keys and common special keys; never accept modifiers as the second key.
        const bool special = (key >= XKB_KEY_F1 && key <= XKB_KEY_F35) || key == XKB_KEY_Return ||
            key == XKB_KEY_KP_Enter || key == XKB_KEY_Escape || key == XKB_KEY_Tab ||
            key == XKB_KEY_BackSpace || (key >= XKB_KEY_Home && key <= XKB_KEY_End) || key == XKB_KEY_Delete;
        if (!special && xkb_keysym_to_utf32(key) < 0x20) return invalid("unknown or unsupported key");
        candidate.keys[index] = key;
    }
    for (auto i = candidate.keys.begin(); i != candidate.keys.end(); ++i)
        if (std::find(i+1, candidate.keys.end(), *i) != candidate.keys.end()) {
            error = "two commands use the same shortcut";
            return false;
        }
    out = candidate;
    error.clear();
    return true;
}
}
