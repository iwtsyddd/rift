#pragma once
#include <array>
#include <cstddef>

namespace rift {
// All nine slots live for the lifetime of the nested session. Windows have a
// stable list address and carry their own slot index across unmap/remap.
inline constexpr std::size_t workspace_count = 9;
struct WindowModes {
    bool maximized{}, fullscreen{};
    // A restore request before mapping may fill an empty workspace, but a new
    // tiled peer must not disappear behind it. Never set for an explicit mode.
    bool startup_maximize{};
    bool exclusive() const { return maximized || fullscreen; }
};

template<class Window>
class Workspaces {
public:
    struct Slot { Window* active{}; WindowModes mode{}; };

    std::size_t current() const { return selected; }
    Slot& here() { return slots[selected]; }
    const Slot& here() const { return slots[selected]; }
    Slot& at(std::size_t i) { return slots.at(i); }

    bool switch_to(std::size_t i) {
        if (i >= slots.size() || selected == i) return false;
        selected = i;
        return true;
    }
    void forget(Window& win, Window* fallback) {
        auto& slot = at(win.workspace);
        if (slot.active == &win) slot = {fallback == &win ? nullptr : fallback, {}};
    }
    bool send_to(std::size_t i, Window* fallback) {
        auto* moving = here().active;
        if (!moving || i >= slots.size() || i == selected) return false;
        forget(*moving, fallback);
        moving->workspace = i;
        // Don't replace another workspace's focus or its exclusive window.
        if (!slots[i].active) slots[i] = {moving, {}};
        return true;
    }
private:
    std::array<Slot, workspace_count> slots{};
    std::size_t selected{};
};
}
