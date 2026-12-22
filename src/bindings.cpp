#include "bindings.hpp"
#include "config_file.hpp"
#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <set>
#include <utility>
#include <glib.h>
#include <xkbcommon/xkbcommon-keysyms.h>

namespace rift {
namespace {
std::string_view trim(std::string_view s) {
    auto first = s.find_first_not_of(" \t\r");
    if (first == s.npos) return {};
    return s.substr(first, s.find_last_not_of(" \t\r") - first + 1);
}
std::optional<Chord> parse_chord(std::string_view s, bool region = false) {
    unsigned extra{};
    if (s.starts_with("Mod+")) s.remove_prefix(4);
    else if (region && (s.starts_with("Ctrl+") || s.starts_with("Shift+"))) extra = no_mod;
    else return {};
    for (;;) {
        const auto plus = s.find('+');
        if (plus == s.npos) break;
        auto name = s.substr(0,plus);
        unsigned flag = name == "Ctrl" ? ctrl : name == "Shift" ? shift : 0u;
        if (!flag || (extra & flag)) return {};
        extra |= flag;
        s.remove_prefix(plus+1);
    }
    if (s.empty() || s.size()>64 ||
        s.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_") != s.npos) return {};
    auto key = xkb_keysym_to_lower(xkb_keysym_from_name(std::string(s).c_str(),XKB_KEYSYM_CASE_INSENSITIVE));
    const bool special = (key >= XKB_KEY_F1 && key <= XKB_KEY_F35) || key == XKB_KEY_Return ||
        key == XKB_KEY_Print || key == XKB_KEY_KP_Enter || key == XKB_KEY_Escape || key == XKB_KEY_Tab ||
        key == XKB_KEY_BackSpace || (key >= XKB_KEY_Home && key <= XKB_KEY_End) || key == XKB_KEY_Delete ||
        (key >= 0x1008ff00 && key <= 0x1008ffff); // named XF86 multimedia keys
    if (!special && xkb_keysym_to_utf32(key) < 0x20) return {};
    return Chord{key, extra};
}
bool parse_command(std::string_view s, Argv& out) {
    // This GLib routine only tokenizes and unquotes. It never expands
    // variables, wildcards or substitutions and doesn't run a shell.
    gchar** args{};
    int argc{};
    if (!g_shell_parse_argv(std::string(s).c_str(), &argc, &args, nullptr)) return false;
    bool ok = argc>0 && argc<=64 && *args[0];
    if (ok) out.assign(args, args+argc);
    g_strfreev(args);
    return ok;
}
}
std::string chord_name(Chord chord) {
    char key[128]{};
    xkb_keysym_get_name(chord.key,key,sizeof key);
    if (chord.extra == no_mod) return key;
    std::string name = chord.extra & no_mod ? "" : "Mod+";
    if (chord.extra & ctrl) name += "Ctrl+";
    if (chord.extra & shift) name += "Shift+";
    return name + key;
}
std::string quote_command(const Argv& argv) {
    std::string out;
    for (const auto& a : argv) {
        if (!out.empty()) out += ' ';
        auto* quoted = g_shell_quote(a.c_str());
        out += quoted;
        g_free(quoted);
    }
    return out;
}
bool Bindings::starts_floating(std::string_view app_id) const {
    return std::ranges::find(float_app_ids, app_id) != float_app_ids.end();
}
Argv Bindings::terminal_argv() const {
    // Preserve the legacy executable-only override; never split it.
    if (auto* env = std::getenv("RIFT_TERMINAL"); env && *env) return {env};
    return terminal_command;
}
Bindings::Bindings() {
    for (size_t i = 0; i < commands.size(); ++i) keys[i].push_back({commands[i].key, i >= base_commands.size()+workspace_count ? shift : 0u});
    keys[static_cast<size_t>(Action::screenshot)][0].extra = no_mod;
    keys[static_cast<size_t>(Action::screenshot_region)][0].extra = no_mod | ctrl | shift;
    keys[static_cast<size_t>(Action::terminal)].push_back({XKB_KEY_t});
}
std::optional<Bindings::Target> Bindings::lookup(Chord chord) const {
    chord.key = xkb_keysym_to_lower(chord.key);
    for (size_t i = 0; i < keys.size(); ++i)
        if (std::ranges::find(keys[i], chord) != keys[i].end()) {
            if (i < base_commands.size()) return static_cast<Action>(i);
            const auto offset=i-base_commands.size();
            return WorkspaceCommand{offset%workspace_count,offset>=workspace_count};
        }
    for (const auto& exec : custom) if (exec.chord == chord) return &exec.argv;
    return {};
}
bool parse_bindings(std::string_view text, Bindings& out, std::string& error) {
    Bindings candidate;
    std::array<bool, commands.size()> seen{};
    bool modifier_seen = false, focus_seen = false, terminal_seen = false;
    if (text.find('\0') != text.npos) { error="NUL in config"; return false; }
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
        if (name == "focus_follows_mouse") {
            if (focus_seen || (value != "true" && value != "false")) return invalid("expected one focus_follows_mouse = true or false");
            focus_seen = true;
            candidate.focus_follows_mouse = value == "true";
            continue;
        }
        if (name == "terminal_command") {
            if (terminal_seen || !parse_command(value, candidate.terminal_command))
                return invalid("expected one terminal_command with an executable and at most 63 arguments");
            terminal_seen = true;
            continue;
        }
        if (name == "float") {
            if (value.empty() || value.find_first_not_of(
                    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789._-") != value.npos)
                return invalid("expected float = exact Wayland app ID");
            if (candidate.starts_floating(value)) return invalid("duplicate float app ID");
            candidate.float_app_ids.emplace_back(value);
            continue;
        }
        if (name.starts_with("exec ") || name.starts_with("exec\t")) {
            auto chord = parse_chord(trim(name.substr(4)));
            Argv argv;
            if (!chord || !parse_command(value,argv) || candidate.custom.size() >= 128)
                return invalid("expected exec Mod+key = executable [args] (max 128 commands, 63 arguments)");
            candidate.custom.push_back({*chord,std::move(argv)});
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
            auto token = trim(rest.substr(0,comma));
            auto chord = name == "screenshot" && token == "Print" ?
                std::optional<Chord>{{XKB_KEY_Print, no_mod}} : parse_chord(token, name == "screenshot_region");
            if (!chord && name == "screenshot_region") return invalid("expected Mod+key or Ctrl/Shift chord");
            if (!chord) return invalid("expected Mod+[Ctrl+][Shift+]XKB_key");
            keys.push_back(*chord);
            if (comma == rest.npos) break;
            rest.remove_prefix(comma + 1);
        }
    }
    std::set<Chord> assigned;
    auto unique = [&](Chord c) {
        if (assigned.insert(c).second) return true;
        error = "two commands use the same shortcut";
        return false;
    };
    for (const auto& custom : candidate.custom) if (!unique(custom.chord)) return false;
    const auto quick=static_cast<size_t>(Action::quick_settings);
    if(!seen[quick])candidate.keys[quick].clear();
    const auto floating=static_cast<size_t>(Action::toggle_floating);
    if (!seen[floating]) candidate.keys[floating].clear();
    const auto terminal = static_cast<size_t>(Action::terminal);
    // The new Mod+t default must not invalidate an older user's explicit
    // assignment to that key. Explicit conflicting bindings always fail.
    if (!seen[terminal]) candidate.keys[terminal].pop_back();
    for (std::size_t i=0; i<candidate.keys.size(); ++i) {
        if (i >= base_commands.size() && !seen[i]) continue;
        for (auto chord : candidate.keys[i]) if (!unique(chord)) return false;
    }
    // Workspace defaults are new: an explicit user chord from a pre-workspace
    // config wins without making the rest of the file invalid.
    for (std::size_t i=base_commands.size(); i<candidate.keys.size(); ++i)
        if (!seen[i] && !assigned.insert(candidate.keys[i].front()).second) candidate.keys[i].clear();
    if (!seen[terminal] && !assigned.contains({XKB_KEY_t})) candidate.keys[terminal].push_back({XKB_KEY_t});
    if(!seen[quick] && !assigned.contains({XKB_KEY_s}))candidate.keys[quick].push_back({XKB_KEY_s});
    if (!seen[floating] && !assigned.contains({XKB_KEY_v})) candidate.keys[floating].push_back({XKB_KEY_v});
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
