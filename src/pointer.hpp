#pragma once
#include <memory>
#include <cstdint>
#include <functional>

struct wl_display;
struct wl_seat;
struct wlr_seat;
struct wlr_pointer;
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
               std::function<void(double,double)> drag_motion, std::function<void(bool,double,double)> end_drag,
               std::function<const char*(double,double)> seam_cursor, std::function<bool(double,double,uint32_t)> shell_press,
               std::function<bool(double,double)> shell_hover,
               std::function<void()> before_press, std::function<void(wlr_surface*)> on_click,
               std::function<void(wlr_surface*)> on_hover,
               std::function<void(wl_seat*)> on_keyboard);
    void add_native(wlr_pointer*);
    void native_active(bool);
    void stop();
    void refresh();
    bool can_select_region() const;
};
}
