#include "quick.hpp"
#include "quick_view.hpp"
#include <cassert>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
using namespace rift::eidos;
int main() {
    std::map<Args, std::string> fixture = {
        {{"pactl", "get-default-sink"}, "speakers\n"},
        {{"pactl", "get-sink-mute", "speakers"}, "Mute: no\n"},
        {{"pactl", "get-sink-volume", "speakers"}, "Volume: front-left: 32768 /  50% / -18.0 dB\n"},
        {{"pactl", "list", "short", "sinks"}, "4\tspeakers\tA\n5\theadphones\tB\n7\t--invalid\tC\n"},
        {{"playerctl", "--list-all"}, "test\n"},
        {{"playerctl", "--player", "test", "status"}, "Playing\n"},
        {{"playerctl", "--player", "test", "metadata", "xesam:title"}, "Night train\n"}};
    Query query = [&](const Args &a) -> Reply {
        auto i = fixture.find(a);
        return i == fixture.end() ? Reply{} : Reply{i->second};
    };
    auto a = *quick_read(Kind::Audio, {}, "", query);
    assert(a.value == "50%" && a.buttons.size() == 3 && a.outputs.size() == 2);
    assert((a.buttons[1].command == Args{"pactl", "set-sink-volume", "speakers", "55%"}));
    assert((a.buttons[2].command == Args{"pactl", "set-sink-mute", "speakers", "1"}));
    assert((a.outputs[1].command == Args{"pactl", "set-default-sink", "headphones"}));
    fixture[{"pactl", "get-sink-volume", "speakers"}] =
        "Volume: left: 32768 / 50% / -18 dB, right: 16384 / 25% / -36 dB\n";
    assert((quick_read(Kind::Audio, {}, "", query)->buttons[1].command ==
            Args{"pactl", "set-sink-volume", "speakers", "55%", "28%"}));
    auto m = *quick_read(Kind::Music, {}, "", query);
    assert(m.value == "Night train" && m.state == Signal::On && m.buttons.size() == 3);
    assert((m.buttons[1].command == Args{"playerctl", "--player", "test", "play-pause"}));
    fixture[{"playerctl", "--player", "test", "metadata", "xesam:title"}] = std::string(4096, 'w');
    assert(quick_read(Kind::Music, {}, "", query)->value.size() == 192);
    std::vector<WidgetSpec> strip;
    std::string error;
    std::vector<CardSpec> order;
    assert(widget_config("return {'wifi',quick={'network',{kind='music',on='note.svg'}}}", {}, strip, error,
                         &order));
    assert(strip.size() == 1 && order.size() == 2 && order[1].icons[0] == "note.svg");
    for (auto invalid :
         {"return {quick={'wifi'}}", "return {quick={'audio','audio'}}", "return {quick={a=1}}",
          "return {quick={{kind='audio',on='../outside'}}}", "return {quick={{kind='audio',cmd='pactl'}}}"})
        assert(!widget_config(invalid, {}, strip, error, &order));
    assert(widget_config("return {quick={}}", {}, strip, error, &order) && order.empty());
    assert(widget_config("return {'bluetooth'}", {}, strip, error, &order) && order.size() == 7);
    for (auto edge : {rift::PanelEdge::Top, rift::PanelEdge::Bottom}) {
        auto v = quick_view({640, 480}, {edge, 28}, Style{}, {a, m}, true, "", false, 0, 1);
        assert(v && v->hits.size() == 8 && v->box.width <= 400 && v->box.height < 240);
        assert(edge == rift::PanelEdge::Top ? v->box.y >= 28 : v->box.y + v->box.height <= 452);
        auto chooser = quick_view({205, 190}, {edge, 28}, Style{}, {a, m}, true, "", true, 0, -1);
        assert(chooser && chooser->hits.size() >= 3);
        for (auto hit : chooser->hits)
            assert(hit.area.x >= 0 && hit.area.y >= 0 && hit.area.x + hit.area.width <= chooser->box.width &&
                   hit.area.y + hit.area.height <= chooser->box.height);
    }
    assert(!quick_view({120, 70}, {rift::PanelEdge::Top, 28}, Style{}, {}, false, "", false, 0, -1));
    std::filesystem::path root;
    {
        char tmp[] = "/tmp/rift-test-quick-XXXXXX";
        assert(mkdtemp(tmp));
        root = tmp;
    }
    struct Clean {
        std::filesystem::path p;
        ~Clean() { std::filesystem::remove_all(p); }
    } clean{root};
    auto put = [&](const std::string &p, const std::string &v) {
        auto path = root / p;
        std::filesystem::create_directories(path.parent_path());
        std::ofstream(path) << v << "\n";
    };
    auto get = [&](Kind k, Sample s = {}) { return quick_read(k, s, root.string(), query); };
    for (auto k : {Kind::Battery, Kind::Backlight, Kind::Dnd})
        assert(!get(k));
    put("power_supply/BAT0/type", "Battery");
    put("power_supply/BAT0/status", "Charging");
    put("power_supply/BAT0/capacity", "75");
    assert(get(Kind::Battery)->value == "75% · Charging");
    put("power_supply/BAT0/scope", "Device");
    assert(!get(Kind::Battery));
    put("backlight/test/max_brightness", "800");
    put("backlight/test/brightness", "400");
    fixture[{"brightnessctl", "-c", "backlight", "-d", "test", "max"}] = "800";
    auto light = *get(Kind::Backlight);
    assert(light.value == "50%" && light.buttons.size() == 2);
    assert(light.buttons[1].command.back() == "440");
    std::filesystem::create_directories(root / "net" / "eth0" / "device");
    put("net/eth0/type", "1");
    put("net/eth0/operstate", "up");
    std::filesystem::create_directories(root / "net" / "wifi0" / "wireless");
    put("net/wifi0/operstate", "up");
    fixture[{"iw", "dev", "wifi0", "link"}] = "Connected to test\n\tSSID: Demo\n\tsignal: -47 dBm\n";
    assert(get(Kind::Network)->value == "Ethernet + Wi-Fi · Demo · -47 dBm");
    std::filesystem::create_directories(root / "bluetooth" / "hci0");
    Args blue = {"busctl",    "--system",        "--auto-start=no",    "get-property",
                 "org.bluez", "/org/bluez/hci0", "org.bluez.Adapter1", "Powered"};
    fixture[blue] = "b false";
    assert(get(Kind::Bluetooth)->value == "Powered off");
    fixture[blue] = "b true";
    fixture[{"bluetoothctl", "devices", "Connected"}] = "Device 12:34:56:78:9A:BC Headset\n";
    assert(get(Kind::Bluetooth)->value == "Headset");
    fixture[{"gdbus", "call", "--session", "--dest", "org.freedesktop.DBus", "--object-path",
             "/org/freedesktop/DBus", "--method", "org.freedesktop.DBus.NameHasOwner",
             "org.freedesktop.Notifications"}] = "(true,)";
    fixture[{"makoctl", "mode"}] = "default\ndo-not-disturb\n";
    assert((get(Kind::Dnd)->buttons[0].command == Args{"makoctl", "mode", "-r", "do-not-disturb"}));
    fixture.clear();
    assert(quick_read(Kind::Music, {}, "", query)->buttons.empty());
    assert(quick_read(Kind::Audio, {}, "", query)->buttons.empty());
    std::cout << "Audio and MPRIS fixture checks passed.\n";
}
