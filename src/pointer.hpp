#pragma once
#include <memory>
#include <cstdint>
#include <functional>

struct wl_display;
struct wl_seat;
struct wlr_seat;
struct wlr_surface;
struct rift_output;
namespace rift {
class Pointer {
    struct State;
    std::unique_ptr<State> state;
public:
    Pointer();
    ~Pointer();
    bool start(wl_display*, wlr_seat*, rift_output*,
               std::function<bool(double,double,uint32_t)> begin_drag,
               std::function<void(double,double)> drag_motion, std::function<void()> end_drag,
               std::function<bool(double,double,uint32_t)> shell_press,
               std::function<void()> before_press, std::function<void(wlr_surface*)> on_click,
               std::function<void(wlr_surface*)> on_hover,
               std::function<void(wl_seat*)> on_keyboard);
    void stop();
    void refresh();
};
}
