#include "bindings.hpp"
#include "config_file.hpp"
#include <algorithm>
#include <cerrno>
#include <cstring>
#include <set>
#include <utility>
#include <xkbcommon/xkbcommon-keysyms.h>

namespace rift {
namespace {
std::string_view trim(std::string_view s) {
    auto first = s.find_first_not_of(" \t\r");
    if (first == s.npos) return {};
    return s.substr(first, s.find_last_not_of(" \t\r") - first + 1);
}
}
Bindings::Bindings() {
    for (size_t i = 0; i < commands.size(); ++i) keys[i].push_back(commands[i].key);
}
std::optional<Action> Bindings::find(xkb_keysym_t sym) const {
    sym = xkb_keysym_to_lower(sym);
    for (size_t i = 0; i < keys.size(); ++i)
        if (std::ranges::find(keys[i], sym) != keys[i].end()) return static_cast<Action>(i);
    return {};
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
        auto it = std::ranges::find(commands, name, &Command::name);
        if (it == commands.end()) return invalid("unknown command");
        auto index = static_cast<std::size_t>(it - commands.begin());
        if (seen[index]) return invalid("duplicate command");
        seen[index] = true;
        auto& keys = candidate.keys[index];
        keys.clear();
        if (value == "none") continue;
        auto rest = value;
        for (;;) {
            if (keys.size() >= 8) return invalid("at most eight shortcuts per command");
            auto comma = rest.find(',');
            auto chord = trim(rest.substr(0, comma));
            if (!chord.starts_with("Mod+") || chord.size() < 5 || chord.size() > 68 ||
                chord.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_",4) != chord.npos)
                return invalid("expected Mod+ followed by a single XKB key name");
            const auto key = xkb_keysym_to_lower(xkb_keysym_from_name(std::string(chord.substr(4)).c_str(), XKB_KEYSYM_CASE_INSENSITIVE));
            // Printable keys and common special keys; never accept modifiers as the second key.
            const bool special = (key >= XKB_KEY_F1 && key <= XKB_KEY_F35) || key == XKB_KEY_Return ||
                key == XKB_KEY_KP_Enter || key == XKB_KEY_Escape || key == XKB_KEY_Tab ||
                key == XKB_KEY_BackSpace || (key >= XKB_KEY_Home && key <= XKB_KEY_End) || key == XKB_KEY_Delete;
            if (!special && xkb_keysym_to_utf32(key) < 0x20) return invalid("unknown or unsupported key");
            if (std::ranges::find(keys, key) != keys.end()) return invalid("duplicate shortcut for command");
            keys.push_back(key);
            if (comma == rest.npos) break;
            rest.remove_prefix(comma + 1);
        }
    }
    std::set<xkb_keysym_t> assigned;
    for (const auto& keys : candidate.keys)
        for (auto key : keys)
            if (!assigned.insert(key).second) {
                error = "two commands use the same shortcut";
                return false;
            }
    out = std::move(candidate);
    error.clear();
    return true;
}
bool load_bindings_file(Bindings& out, std::string& error) {
    auto text = read_config(config_path("keys.conf"), error);
    if (!text && error != std::strerror(ENOENT)) return false;
    return parse_bindings(text ? std::string_view(*text) : std::string_view{}, out, error);
}
}
