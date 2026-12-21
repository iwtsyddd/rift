#include "widgets.hpp"
#include <algorithm>
#include <array>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <net/route.h>

namespace rift::eidos {
namespace fs = std::filesystem;
namespace {
std::string value(const fs::path& path) {
    std::ifstream in(path);
    std::array<char,32> buf{};
    if (!in.getline(buf.data(),buf.size())) return {};
    return buf.data();
}
template <typename F> void entries(const fs::path& path, F f) {
    std::error_code ec;
    fs::directory_iterator it(path,ec), end;
    for (int i = 0; !ec && it != end && i < 256; it.increment(ec), ++i) f(it->path());
}
Signal link_state(const fs::path& dev) {
    const auto state = value(dev/"operstate");
    if (state == "up") return Signal::On;
    if (state == "down" || state == "lowerlayerdown" || state == "dormant" ||
        state == "notpresent" || state == "testing") return Signal::Off;
    auto carrier = value(dev/"carrier");
    return carrier == "1" ? Signal::On : carrier == "0" ? Signal::Off : Signal::Unknown;
}
struct Link {
    std::string name;
    Transport transport;
    Signal state;
};
// Read only the kernel's main-table default routes. A VPN or bridge route
// does not prove which physical interface carries it. Never send a probe.
const Link* preferred(const fs::path& path, bool ipv6, const std::vector<Link>& links, bool physical) {
    std::ifstream in(path);
    char line[256];
    const Link* best = nullptr;
    unsigned best_metric{};
    for (unsigned n = 0; n < 4096 && in.getline(line, sizeof line); ++n) {
        char dev[64]{};
        unsigned metric{}, flags{};
        if (ipv6) {
            char dest[33]{}, src[33]{};
            unsigned dest_len{}, src_len{};
            if (std::sscanf(line, "%32s %x %32s %x %*32s %x %*x %*x %x %63s",
                            dest, &dest_len, src, &src_len, &metric, &flags, dev) != 7 ||
                dest_len != 0 || src_len != 0 ||
                std::string_view(dest) != "00000000000000000000000000000000" ||
                std::string_view(src) != "00000000000000000000000000000000") continue;
        } else {
            unsigned dest{}, mask{};
            if (std::sscanf(line, "%63s %x %*x %x %*u %*u %u %x",
                            dev, &dest, &flags, &metric, &mask) != 5 || dest != 0 || mask != 0) continue;
        }
        if (!(flags & RTF_UP) || (flags & RTF_REJECT) || (best && metric >= best_metric)) continue;
        auto found = std::ranges::find(links, std::string_view(dev), &Link::name);
        if (found != links.end() && (found->transport != Transport::Other) == physical &&
            (found->state == Signal::On || (!physical && found->state == Signal::Unknown))) {
            best = &*found;
            best_metric = metric;
        }
    }
    return best;
}
void merge(Signal& into, Signal v) {
    if (v == Signal::On || (v == Signal::Off && into == Signal::Unknown)) into = v;
}
}
Sample read_status(const std::string& sys_class, const std::string& proc_net) {
    Sample sample;
    const auto root = fs::path(sys_class);
    const auto routes = proc_net.empty() && sys_class == "/sys/class" ? fs::path("/proc/net") : fs::path(proc_net);
    std::vector<Link> links;
    const auto net = root/"net";
    std::error_code scan_error;
    fs::directory_iterator it(net, scan_error), end;
    for (unsigned n = 0; !scan_error && it != end && n < 256; ++n, it.increment(scan_error)) {
        const auto dev = it->path();
        auto name = dev.filename().string();
        if (name == "lo") continue;
        std::error_code ec;
        const bool wifi = fs::exists(dev/"wireless", ec) || fs::exists(dev/"phy80211", ec);
        const auto kind = wifi ? Transport::Wifi
            : value(dev/"type") == "1" && fs::exists(dev/"device", ec) ? Transport::Ethernet : Transport::Other;
        const auto state = link_state(dev);
        if (wifi) merge(sample.wifi, state);
        links.push_back({std::move(name), kind, state});
    }

    // IPv4 and IPv6 priorities are not comparable. Prefer a known physical
    // IPv4 default, then IPv6; fall back to a live carrier rather than the VPN.
    const Link* chosen = nullptr;
    if (!routes.empty()) {
        chosen = preferred(routes/"route", false, links, true);
        if (!chosen) chosen = preferred(routes/"ipv6_route", true, links, true);
    }
    if (!chosen) {
        for (const auto& link : links) {
            if (link.state != Signal::On || link.transport == Transport::Other) continue;
            if (!chosen || (link.transport != chosen->transport && link.transport == Transport::Ethernet) ||
                (link.transport == chosen->transport && link.name < chosen->name)) chosen = &link;
        }
    }
    if (!chosen && !routes.empty()) {
        chosen = preferred(routes/"route", false, links, false);
        if (!chosen) chosen = preferred(routes/"ipv6_route", true, links, false);
    }
    if (chosen) sample.network = {Signal::On, chosen->transport, chosen->name};
    else if (!scan_error && it == end && std::ranges::all_of(links, [](const Link& link) {
        return link.state == Signal::Off;
    })) sample.network.state = Signal::Off;
    entries(root/"rfkill",[&](const auto& dev){
        if (value(dev/"type") != "bluetooth") return;
        auto soft = value(dev/"soft"), hard = value(dev/"hard");
        if (soft == "1" || hard == "1") merge(sample.bluetooth,Signal::Off);
        else if (soft == "0" && hard == "0") merge(sample.bluetooth,Signal::On);
    });
    std::time_t now = std::time(nullptr);
    std::tm local{};
    if (localtime_r(&now,&local)) { sample.hour = local.tm_hour; sample.minute = local.tm_min; }
    return sample;
}
}
