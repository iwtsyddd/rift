#include "widgets.hpp"
#include <algorithm>
#include <array>
#include <ctime>
#include <filesystem>
#include <fstream>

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
void merge(Signal& into, Signal v) {
    if (v == Signal::On || (v == Signal::Off && into == Signal::Unknown)) into = v;
}
}
Sample read_status(const std::string& sys_class) {
    Sample sample;
    const auto root = fs::path(sys_class);
    entries(root/"net",[&](const auto& dev){
        std::error_code ec;
        if (!fs::exists(dev/"wireless",ec) && !fs::exists(dev/"phy80211",ec)) return;
        const auto state = value(dev/"operstate");
        if (state == "up") merge(sample.wifi,Signal::On);
        else if (state == "down" || state == "lowerlayerdown" || state == "dormant" ||
                 state == "notpresent" || state == "testing") merge(sample.wifi,Signal::Off);
        else {
            auto carrier = value(dev/"carrier");
            if (carrier == "0" || carrier == "1") merge(sample.wifi,carrier=="1"?Signal::On:Signal::Off);
        }
    });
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
