#include "quick.hpp"
#include <algorithm>
#include <charconv>
#include <filesystem>
#include <fstream>
#include <glib.h>
#include <unistd.h>
namespace rift::eidos {
namespace {
std::string trim(std::string s) {
    while (!s.empty() && (s.back() == '\n' || s.back() == '\r'))
        s.pop_back();
    return s;
}
std::vector<std::string> lines(const std::string &text) {
    std::vector<std::string> v;
    for (size_t p = 0; p < text.size() && v.size() < 128;) {
        auto n = text.find('\n', p);
        v.push_back(trim(text.substr(p, n - p)));
        if (n == text.npos)
            break;
        p = n + 1;
    }
    return v;
}
bool id(const std::string &s) {
    return !s.empty() && s.size() <= 192 && s[0] != '-' &&
           s.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVW"
                               "XYZ0123456789_-.") == s.npos;
}
std::string label(std::string s, std::string fallback) {
    if (s.size() > 192) {
        s.resize(192);
        while (!s.empty() && !g_utf8_validate(s.data(), s.size(), nullptr))
            s.pop_back();
    }
    return !s.empty() && widget_text(s, 192) ? s : fallback;
}
int number(std::string_view s, int max = 100) {
    int n = -1;
    auto [p, e] = std::from_chars(s.data(), s.data() + s.size(), n);
    return e == std::errc{} && p == s.data() + s.size() && n >= 0 && n <= max ? n : -1;
}
Card audio(const Query &q) {
    Card c{Kind::Audio, "Sound", "Unavailable"};
    auto r = q({"pactl", "get-default-sink"});
    if (!r)
        return c;
    auto sink = trim(*r);
    if (!id(sink))
        return c;
    auto m = q({"pactl", "get-sink-mute", sink}), v = q({"pactl", "get-sink-volume", sink});
    if (!m || !v || (trim(*m) != "Mute: yes" && trim(*m) != "Mute: no"))
        return c;
    std::vector<int> channels;
    for (size_t p = 0; (p = v->find('%', p)) != v->npos; ++p) {
        if (p == 0 || channels.size() == 32)
            return c;
        auto start = v->find_last_not_of("0123456789", p - 1) + 1;
        int n = number(std::string_view(*v).substr(start, p - start), 999);
        if (n < 0)
            return c;
        channels.push_back(n);
    }
    if (channels.empty())
        return c;
    int peak = *std::ranges::max_element(channels);
    bool muted = trim(*m) == "Mute: yes";
    c.state = muted ? Signal::Off : Signal::On;
    c.value = std::to_string(peak) + "%" + (muted ? " · Muted" : "");
    for (auto [caption, n] : {std::pair{"−", -5}, {"+", 5}}) {
        int target = std::clamp(peak + n, 0, n < 0 ? 999 : 100);
        if ((n > 0 && peak >= 100) || target == peak)
            continue;
        Args command{"pactl", "set-sink-volume", sink};
        for (int channel : channels) {
            // Preserve the channel balance. Increasing from silence raises all
            // channels.
            int scaled = peak ? (channel * target + peak / 2) / peak : target;
            command.push_back(std::to_string(scaled) + "%");
        }
        c.buttons.push_back({n < 0 ? ControlId::Decrease : ControlId::Increase, caption, std::move(command)});
    }
    c.buttons.push_back(
        {ControlId::Mute, muted ? "Unmute" : "Mute", {"pactl", "set-sink-mute", sink, muted ? "0" : "1"}});
    if (auto sinks = q({"pactl", "list", "short", "sinks"}))
        for (auto &line : lines(*sinks)) {
            auto t = line.find('\t');
            if (t == line.npos)
                continue;
            auto name = line.substr(t + 1, line.find('\t', t + 1) - t - 1);
            if (!id(name) || c.outputs.size() >= 16)
                continue;
            c.outputs.push_back({ControlId::ChooseOutput,
                                 (name == sink ? "✓ " : "") + name,
                                 {"pactl", "set-default-sink", name}});
        }
    return c;
}
Card music(const Query &q) {
    Card c{Kind::Music, "Music", "No player"};
    auto list = q({"playerctl", "--list-all"});
    if (!list)
        return c;
    auto players = lines(*list);
    auto player = std::ranges::find_if(players, id);
    if (player == players.end())
        return c;
    Args prefix{"playerctl", "--player", *player};
    auto query = [&](std::initializer_list<std::string> a) {
        auto cmd = prefix;
        cmd.insert(cmd.end(), a);
        return q(cmd);
    };
    auto status = query({"status"});
    if (!status)
        return c;
    auto state = trim(*status);
    if (state != "Playing" && state != "Paused" && state != "Stopped")
        return c;
    c.state = state == "Playing" ? Signal::On : Signal::Off;
    auto title = query({"metadata", "xesam:title"});
    c.value = title ? label(trim(*title), *player) : *player;
    struct Transport {
        ControlId id;
        const char *label, *verb;
    };
    for (auto [id, name, verb] : {Transport{ControlId::Previous, "‹", "previous"},
                                  {ControlId::PlayPause, state == "Playing" ? "Pause" : "Play", "play-pause"},
                                  {ControlId::Next, "›", "next"}}) {
        auto cmd = prefix;
        cmd.push_back(verb);
        c.buttons.push_back({id, name, std::move(cmd)});
    }
    return c;
}
} // namespace
namespace fs = std::filesystem;
static std::string sysval(const fs::path &p) {
    std::ifstream f(p);
    char v[96]{};
    return f.getline(v, sizeof v) ? std::string(v) : "";
}
static std::vector<fs::path> devices(const fs::path &dir) {
    std::vector<fs::path> out;
    std::error_code e;
    for (fs::directory_iterator it(dir, e), end; !e && it != end && out.size() < 128; it.increment(e))
        out.push_back(it->path());
    std::ranges::sort(out);
    return out;
}
static Card network(const std::string &sys, const Sample &s, const Query &q) {
    Card c{Kind::Network, "Network", "No active link", Signal::Off};
    bool wired = false;
    std::string wifi;
    for (const auto &dev : devices(fs::path(sys) / "net")) {
        std::error_code ec;
        if (sysval(dev / "operstate") != "up")
            continue;
        auto name = dev.filename().string();
        if (!id(name))
            continue;
        if (fs::exists(dev / "wireless", ec) || fs::exists(dev / "phy80211", ec)) {
            if (!wifi.empty())
                continue;
            wifi = "Wi-Fi";
            auto r = q({"iw", "dev", name, "link"});
            if (r)
                for (auto &line : lines(*r)) {
                    auto p = line.find_first_not_of(" \t");
                    if (p == line.npos)
                        continue;
                    auto info = line.substr(p);
                    if (info.starts_with("SSID: "))
                        wifi += " · " + label(info.substr(6), "Hidden network");
                    if (info.starts_with("signal: "))
                        wifi += " · " + label(info.substr(8), "—");
                }
            if (!r)
                if (auto nm = q({"nmcli", "-e", "no", "-g", "GENERAL.CONNECTION", "device", "show", name})) {
                    if (!trim(*nm).empty() && trim(*nm) != "--")
                        wifi += " · " + label(trim(*nm), "Connected");
                }
        } else if (sysval(dev / "type") == "1" && fs::exists(dev / "device", ec))
            wired = true;
    }
    if (!wifi.empty() || wired) {
        c.state = Signal::On;
        c.value = (wired ? "Ethernet" : "") + std::string(wired && !wifi.empty() ? " + " : "") + wifi;
    } else if (s.wifi == Signal::On) {
        c.value = "Wi-Fi connected";
        c.state = Signal::On;
    }
    return c;
}
std::optional<Card> quick_read(Kind k, const Sample &s, const std::string &sys, const Query &q) {
    if (k == Kind::Audio)
        return audio(q);
    if (k == Kind::Music)
        return music(q);
    if (k == Kind::Network)
        return network(sys, s, q);
    if (k == Kind::Bluetooth) {
        Card c{k, "Bluetooth",
               s.bluetooth == Signal::On    ? "Unblocked · power unknown"
               : s.bluetooth == Signal::Off ? "Blocked"
                                            : "Unavailable",
               s.bluetooth};
        if (s.bluetooth != Signal::Off) {
            int checked = 0;
            for (const auto &dev : devices(fs::path(sys) / "bluetooth")) {
                auto name = dev.filename().string();
                if (!name.starts_with("hci") || number(std::string_view(name).substr(3), 65535) < 0)
                    continue;
                if (++checked > 4)
                    break;
                auto p = q({"busctl", "--system", "--auto-start=no", "get-property", "org.bluez",
                            "/org/bluez/" + name, "org.bluez.Adapter1", "Powered"});
                if (p && trim(*p) == "b true") {
                    c.state = Signal::On;
                    c.value = "Powered on";
                    break;
                }
                if (p && trim(*p) == "b false") {
                    c.state = Signal::Off;
                    c.value = "Powered off";
                }
            }
        }
        if (c.state == Signal::On && c.value == "Powered on")
            if (auto r = q({"bluetoothctl", "devices", "Connected"})) {
                std::string names;
                for (const auto &line : lines(*r)) {
                    if (!line.starts_with("Device ") || line.size() <= 25 || line[24] != ' ')
                        continue;
                    if (!names.empty())
                        names += " · ";
                    names += label(line.substr(25), "Device");
                    if (names.size() >= 160)
                        break;
                }
                c.value = names.empty() ? "No connected devices" : label(names, "Connected");
            }
        return c;
    }
    if (k == Kind::Battery)
        for (const auto &dev : devices(fs::path(sys) / "power_supply")) {
            if (sysval(dev / "type") != "Battery" || sysval(dev / "scope") == "Device" ||
                sysval(dev / "present") == "0")
                continue;
            int n = number(sysval(dev / "capacity"));
            if (n < 0)
                continue;
            auto state = sysval(dev / "status");
            return Card{k, "Battery", std::to_string(n) + "% · " + label(state, "Unknown"),
                        state == "Charging" || state == "Full" ? Signal::On : Signal::Off};
        }
    if (k == Kind::Backlight)
        for (const auto &dev : devices(fs::path(sys) / "backlight")) {
            auto name = dev.filename().string();
            if (!id(name))
                continue;
            int max = number(sysval(dev / "max_brightness"), 1000000000),
                now = number(sysval(dev / "brightness"), max);
            if (max <= 0 || now < 0)
                continue;
            int n = int((100LL * now + max / 2) / max);
            Card c{k, "Brightness", std::to_string(n) + "%", Signal::On};
            if (access((dev / "brightness").c_str(), W_OK) == 0 &&
                q({"brightnessctl", "-c", "backlight", "-d", name, "max"}))
                for (auto [caption, delta] : {std::pair{"−", -5}, {"+", 5}}) {
                    int target = std::clamp(n + delta, 1, 100);
                    if (target == n || (delta < 0 && n <= 1))
                        continue;
                    // At least one hardware step; do not turn off the only visible
                    // display.
                    auto raw = std::clamp((int64_t(target) * max + 50) / 100, int64_t(1), int64_t(max));
                    c.buttons.push_back(
                        {delta < 0 ? ControlId::Decrease : ControlId::Increase,
                         caption,
                         {"brightnessctl", "-q", "-c", "backlight", "-d", name, "set", std::to_string(raw)}});
                }
            return c;
        }
    if (k == Kind::Dnd) {
        // NameHasOwner talks only to the existing bus; do not start a daemon to
        // look at its modes.
        auto owner = q({"gdbus", "call", "--session", "--dest", "org.freedesktop.DBus", "--object-path",
                        "/org/freedesktop/DBus", "--method", "org.freedesktop.DBus.NameHasOwner",
                        "org.freedesktop.Notifications"});
        if (!owner || trim(*owner) != "(true,)")
            return {};
        auto modes = q({"makoctl", "mode"});
        if (!modes)
            return {};
        auto v = lines(*modes);
        bool on = std::ranges::find(v, "do-not-disturb") != v.end();
        Card c{k, "Do not disturb", on ? "On · mako" : "Off · mako", on ? Signal::On : Signal::Off};
        c.buttons.push_back({ControlId::ToggleDnd,
                             on ? "Disable" : "Enable",
                             {"makoctl", "mode", on ? "-r" : "-a", "do-not-disturb"}});
        return c;
    }
    return {};
}
void present_card(Card &card, const CardSpec &spec) {
    if (!spec.title.empty())
        card.title = spec.title;
    card.show_value = spec.show_value;
    card.show_icon = spec.show_icon;
    card.layout = spec.layout;
    if (!card.outputs.empty())
        card.buttons.push_back({ControlId::Outputs, "Out", {}});
    if (!spec.controls)
        return;

    std::vector<Control> visible;
    for (const auto &control : *spec.controls) {
        auto it = std::ranges::find(card.buttons, control.id, &Control::id);
        if (it == card.buttons.end())
            continue; // An unsupported or currently unavailable action is not a
                      // button.
        if (!control.label.empty()) {
            it->label = control.label;
            it->custom_label = true;
        }
        visible.push_back(std::move(*it));
    }
    card.buttons = std::move(visible);
    // Hidden controls must not remain actionable through a stale picker/snapshot.
    if (std::ranges::find(card.buttons, ControlId::Outputs, &Control::id) == card.buttons.end())
        card.outputs.clear();
}
} // namespace rift::eidos
