#pragma once
#include "widgets.hpp"
#include <functional>
#include <memory>
#include <systemd/sd-bus.h>

namespace rift::eidos {
class Tray {
public:
    Tray();
    ~Tray();
    Tray(const Tray&) = delete;
    Tray& operator=(const Tray&) = delete;
    bool start(sd_bus*, std::function<void()> changed);
    struct MenuEntry {
        int32_t id{};
        std::string label;
        bool enabled{}, separator{};
    };
    const std::vector<MenuEntry>& menu() const;
    void choose(int32_t id);
    void close_menu();
    void stop();
    const std::vector<Widget>& widgets() const;
    void click(std::string_view tray_id, bool context, int x, int y);
private:
    struct State;
    std::unique_ptr<State> state_;
};
}
