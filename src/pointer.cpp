#include "pointer.hpp"
#include "output.h"
#include "hook.hpp"
#include "relative-pointer-client.h"
extern "C" {
#include <wlr/types/wlr_cursor_shape_v1.h>
#include <wlr/types/wlr_relative_pointer_v1.h>
#include <wlr/types/wlr_seat.h>
#include <wlr/types/wlr_compositor.h>
}
#include <wayland-client.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cstring>

namespace rift {
namespace {
uint32_t now_ms() {
    using namespace std::chrono;
    return static_cast<uint32_t>(duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
}
}

struct Pointer::State {
    wl_display* display{};
    wlr_seat* seat{};
    rift_output* g{};
    wl_surface* wrapper{};
    wl_registry* registry{};
    wl_seat* host_seat{};
    wl_pointer* host_pointer{};
    uint32_t seat_name{}, relative_name{};
    zwp_relative_pointer_manager_v1* host_relative_manager{};
    zwp_relative_pointer_v1* host_relative{};
    wlr_relative_pointer_manager_v1* relative_manager{};
    rift_cursor_image* image{};
    Hook set_cursor, set_shape, focus_changed, target_unmap, target_gone;
    std::function<bool(double,double,uint32_t)> begin_drag,shell_press;
    std::function<void(double,double)> drag_motion;
    std::function<void()> end_drag;
    uint32_t drag_button{};
    std::function<void()> before_press;
    std::function<void(wlr_surface*)> on_click, on_hover;
    std::function<void(wl_seat*)> on_keyboard;
    bool host_has_keyboard{};
    wlr_surface* target{};
    bool inside{};
    double x{}, y{};
    uint32_t enter_floor{};
    struct Axis { bool send{}, stop{}; uint32_t time{}, stop_time{}; double delta{}; int32_t steps{}; uint32_t direction{}; };
    std::array<Axis, 2> axes{};
    uint32_t source = WL_POINTER_AXIS_SOURCE_WHEEL;

    void flush_axes() {
        for (size_t i = 0; i < axes.size(); ++i) {
            const auto& a = axes[i];
            if (inside && !drag_button && a.send)
                wlr_seat_pointer_notify_axis(seat, a.time, static_cast<wl_pointer_axis>(i), a.delta,
                    a.steps, static_cast<wl_pointer_axis_source>(source),
                    static_cast<wl_pointer_axis_relative_direction>(a.direction));
            if (inside && !drag_button && a.stop)
                wlr_seat_pointer_notify_axis(seat, a.stop_time, static_cast<wl_pointer_axis>(i), 0, 0,
                    static_cast<wl_pointer_axis_source>(source),
                    static_cast<wl_pointer_axis_relative_direction>(a.direction));
        }
        axes = {};
        source = WL_POINTER_AXIS_SOURCE_WHEEL;
    }
    void frame() {
        flush_axes();
        if (inside && !drag_button) wlr_seat_pointer_notify_frame(seat);
    }
    bool owns_cursor(wlr_seat_client* client, uint32_t serial) const {
        return inside && client && client == seat->pointer_state.focused_client &&
            // Do not accept an enter from a previous visit even to this same
            // client. A pointer bound after focus may get a newer enter.
            uint32_t(serial - enter_floor) < 0x80000000u &&
            wlr_seat_client_validate_event_serial(client, serial);
    }
    void cursor_request(void* data) {
        auto* e = static_cast<wlr_seat_pointer_request_set_cursor_event*>(data);
        if (owns_cursor(e->seat_client, e->serial))
            rift_cursor_surface(image, e->surface, e->hotspot_x, e->hotspot_y);
    }
    void shape_request(void* data) {
        auto* e = static_cast<wlr_cursor_shape_manager_v1_request_set_shape_event*>(data);
        if (e->device_type == WLR_CURSOR_SHAPE_MANAGER_V1_DEVICE_TYPE_POINTER &&
            owns_cursor(e->seat_client, e->serial)) rift_cursor_shape(image, wlr_cursor_shape_v1_name(e->shape));
    }
    void drop_target() {
        target_unmap.reset(); target_gone.reset(); target = nullptr;
    }
    void cancel_buttons() {
        // Balance only buttons actually forwarded to this seat. Physical ups
        // arriving later are ignored rather than leaking to a different client.
        auto& p = seat->pointer_state;
        while (p.button_count)
            wlr_seat_pointer_notify_button(seat, now_ms(), p.buttons[p.button_count - 1].button,
                WL_POINTER_BUTTON_STATE_RELEASED);
        wlr_seat_pointer_notify_frame(seat);
        drop_target();
    }
    void lost_target(void*) {
        cancel_buttons();
        wlr_seat_pointer_notify_clear_focus(seat);
    }
    void focus_change(void*) {
        enter_floor = wl_display_get_serial(display);
        rift_cursor_shape(image, "default");
    }
    void leave() {
        if (!inside) return;
        frame();
        inside = false;
        if (drag_button) { drag_button=0; end_drag(); }
        lost_target(nullptr);
        rift_cursor_shape(image, "default");
    }
    void route(uint32_t t, bool movement) {
        if (!inside || drag_button) return;
        double sx = x, sy = y;
        auto* s = target;
        if (s && !rift_surface_coords(s, &sx, &sy)) { lost_target(nullptr); s = nullptr; }
        if (!s) {
            sx = x; sy = y;
            s = rift_surface_at(g, x, y);
            if (s && !rift_surface_coords(s, &sx, &sy)) s = nullptr;
        }
        if (!s) {
            wlr_seat_pointer_notify_clear_focus(seat); return;
        }
        if (!target && seat->pointer_state.focused_surface != s)
            wlr_seat_pointer_notify_enter(seat, s, sx, sy);
        auto& p = seat->pointer_state;
        if (p.focused_surface == s && (movement || p.sx != sx || p.sy != sy))
            wlr_seat_pointer_notify_motion(seat, t, sx, sy);
        // Only physical parent motion/entry may activate a window. Scene
        // refreshes (including every output frame) must not undo keyboard focus.
        if (movement && !target && p.focused_surface == s) on_hover(s);
    }
    void move(double lx, double ly, uint32_t t, bool enter) {
        const bool changed = enter || lx != x || ly != y;
        x = lx; y = ly;
        if (!inside) return;
        // Image position is clipped to the output, not the grab coordinates.
        rift_cursor_move(image, x, y);
        if (drag_button) drag_motion(x,y); else route(t, changed);
    }
    void button(uint32_t t, uint32_t b, uint32_t value) {
        if (!inside) return;
        if (drag_button) {
            if (b==drag_button && value==WL_POINTER_BUTTON_STATE_RELEASED) {
                drag_button=0; end_drag(); route(t,false);
            }
            return;
        }
        route(t, false);
        auto& p = seat->pointer_state;
        const bool held = std::any_of(p.buttons, p.buttons + p.button_count,
            [b](const auto& k){ return k.button == b; });
        if (value == WL_POINTER_BUTTON_STATE_PRESSED) {
            if (held || p.button_count >= WLR_POINTER_BUTTONS_CAP) return;
            if (!p.button_count && !wlr_seat_pointer_has_grab(seat) && shell_press(x,y,b)) return;
            if (!p.button_count && !wlr_seat_pointer_has_grab(seat) && begin_drag(x,y,b)) {
                drag_button=b; return;
            }
            // Popup grabs need the outside click even when the hit is empty.
            if (!p.focused_surface && !wlr_seat_pointer_has_grab(seat)) return;
            before_press(); // A pending modifier belongs to the client for a mouse chord.
            const bool first = !p.button_count;
            auto serial = wlr_seat_pointer_notify_button(seat, t, b, WL_POINTER_BUTTON_STATE_PRESSED);
            if (serial && !target && p.focused_surface) {
                target = p.focused_surface;
                target_unmap.connect<&State::lost_target>(&target->events.unmap, this);
                target_gone.connect<&State::lost_target>(&target->events.destroy, this);
                if (first) on_click(target); // actual recipient, never the tile under a drag
            }
        } else if (held) {
            wlr_seat_pointer_notify_button(seat, t, b, WL_POINTER_BUTTON_STATE_RELEASED);
            if (!p.button_count) {
                // Finish the old client's button group before changing focus.
                wlr_seat_pointer_notify_frame(seat);
                drop_target();
                route(t, false);
            }
        }
    }

    // One single-output, single-seat child. Use the wrapper's existing backend
    // connection and event queue: device motion alone has no parent leave event.
    // This observer makes no parent cursor, lock or confinement requests.
    static constexpr wl_pointer_listener pointer_events{
        .enter = [](void* d, wl_pointer*, uint32_t, wl_surface* s, wl_fixed_t x, wl_fixed_t y) {
            auto& p = *static_cast<State*>(d);
            if (s != p.wrapper) { p.leave(); return; }
            p.inside = true;
            p.move(wl_fixed_to_double(x), wl_fixed_to_double(y), now_ms(), true);
        },
        .leave = [](void* d, wl_pointer*, uint32_t, wl_surface*) { static_cast<State*>(d)->leave(); },
        .motion = [](void* d, wl_pointer*, uint32_t t, wl_fixed_t x, wl_fixed_t y) {
            auto& p = *static_cast<State*>(d);
            p.move(wl_fixed_to_double(x), wl_fixed_to_double(y), t, false);
            if (wl_pointer_get_version(p.host_pointer) < 5) p.frame();
        },
        .button = [](void* d, wl_pointer*, uint32_t, uint32_t t, uint32_t b, uint32_t s) {
            auto& p = *static_cast<State*>(d); p.button(t, b, s);
            if (wl_pointer_get_version(p.host_pointer) < 5) p.frame();
        },
        .axis = [](void* d, wl_pointer*, uint32_t t, uint32_t ax, wl_fixed_t v) {
            auto& p = *static_cast<State*>(d);
            if (ax < 2) { auto& a = p.axes[ax]; a.send = true; a.time = t; a.delta += wl_fixed_to_double(v); }
            if (wl_pointer_get_version(p.host_pointer) < 5) p.frame();
        },
        .frame = [](void* d, wl_pointer*) { static_cast<State*>(d)->frame(); },
        .axis_source = [](void* d, wl_pointer*, uint32_t s) { static_cast<State*>(d)->source = s; },
        .axis_stop = [](void* d, wl_pointer*, uint32_t t, uint32_t ax) {
            auto& p = *static_cast<State*>(d);
            if (ax < 2) { auto& a = p.axes[ax]; a.stop = true; a.stop_time = t; }
        },
        .axis_discrete = [](void* d, wl_pointer*, uint32_t ax, int32_t n) {
            if (ax < 2) static_cast<State*>(d)->axes[ax].steps = static_cast<int32_t>(
                std::clamp<int64_t>(int64_t(n) * WLR_POINTER_AXIS_DISCRETE_STEP, INT32_MIN, INT32_MAX));
        },
        .axis_value120 = [](void* d, wl_pointer*, uint32_t ax, int32_t n) {
            if (ax < 2) static_cast<State*>(d)->axes[ax].steps = n;
        },
        .axis_relative_direction = [](void* d, wl_pointer*, uint32_t ax, uint32_t dir) {
            if (ax < 2) static_cast<State*>(d)->axes[ax].direction = dir;
        },
#ifdef WL_POINTER_WARP_SINCE_VERSION
        .warp = nullptr, // bind at most v9
#endif
    };
    void relative() {
        if (!host_relative_manager || !host_pointer || host_relative) return;
        host_relative = zwp_relative_pointer_manager_v1_get_relative_pointer(host_relative_manager, host_pointer);
        static constexpr zwp_relative_pointer_v1_listener listener{
            [](void* d, zwp_relative_pointer_v1*, uint32_t hi, uint32_t lo,
               wl_fixed_t dx, wl_fixed_t dy, wl_fixed_t ux, wl_fixed_t uy) {
                auto& p = *static_cast<State*>(d);
                if (p.inside && !p.drag_button && p.relative_manager && p.seat->pointer_state.focused_surface)
                    wlr_relative_pointer_manager_v1_send_relative_motion(p.relative_manager, p.seat,
                        (uint64_t(hi) << 32) | lo, wl_fixed_to_double(dx), wl_fixed_to_double(dy),
                        wl_fixed_to_double(ux), wl_fixed_to_double(uy));
            }
        };
        if (host_relative) zwp_relative_pointer_v1_add_listener(host_relative, &listener, this);
    }
    void remove_pointer() {
        leave();
        if (host_relative) { zwp_relative_pointer_v1_destroy(host_relative); host_relative = nullptr; }
        if (host_pointer) {
            if (wl_pointer_get_version(host_pointer) >= WL_POINTER_RELEASE_SINCE_VERSION)
                wl_pointer_release(host_pointer);
            else wl_pointer_destroy(host_pointer);
            host_pointer = nullptr;
            wlr_seat_set_capabilities(seat, seat->capabilities & ~WL_SEAT_CAPABILITY_POINTER);
        }
    }
    void keyboard_capability(wl_seat* available) {
        if (host_has_keyboard == bool(available)) return;
        host_has_keyboard = available;
        on_keyboard(available);
    }
    void remove_seat() {
        keyboard_capability(nullptr);
        remove_pointer();
        if (host_seat) {
            if (wl_seat_get_version(host_seat) >= WL_SEAT_RELEASE_SINCE_VERSION) wl_seat_release(host_seat);
            else wl_seat_destroy(host_seat);
            host_seat = nullptr;
        }
        seat_name = 0;
    }
    static constexpr wl_seat_listener seat_events{
        .capabilities = [](void* d, wl_seat* s, uint32_t caps) {
            auto& p = *static_cast<State*>(d);
            p.keyboard_capability((caps & WL_SEAT_CAPABILITY_KEYBOARD) ? s : nullptr);
            if (!(caps & WL_SEAT_CAPABILITY_POINTER)) { p.remove_pointer(); return; }
            if (p.host_pointer) return;
            p.host_pointer = wl_seat_get_pointer(s);
            wl_pointer_add_listener(p.host_pointer, &pointer_events, &p);
            wlr_seat_set_capabilities(p.seat, p.seat->capabilities | WL_SEAT_CAPABILITY_POINTER);
            p.relative();
        },
        .name = [](void*, wl_seat*, const char*) {},
    };
    static constexpr wl_registry_listener globals{
        .global = [](void* d, wl_registry* r, uint32_t n, const char* iface, uint32_t v) {
            auto& p = *static_cast<State*>(d);
            if (!std::strcmp(iface, "wl_seat") && !p.host_seat) {
                p.seat_name = n;
                p.host_seat = static_cast<wl_seat*>(wl_registry_bind(r,n,&wl_seat_interface,std::min(v,9u)));
                wl_seat_add_listener(p.host_seat, &seat_events, &p);
            } else if (!std::strcmp(iface, "zwp_relative_pointer_manager_v1") && !p.host_relative_manager) {
                p.relative_name = n;
                p.host_relative_manager = static_cast<zwp_relative_pointer_manager_v1*>(wl_registry_bind(
                    r, n, &zwp_relative_pointer_manager_v1_interface, 1));
                if (!p.relative_manager) p.relative_manager = wlr_relative_pointer_manager_v1_create(p.display);
                p.relative();
            }
        },
        .global_remove = [](void* d, wl_registry*, uint32_t n) {
            auto& p = *static_cast<State*>(d);
            if (n == p.seat_name) p.remove_seat();
            if (n == p.relative_name) {
                if (p.host_relative) zwp_relative_pointer_v1_destroy(p.host_relative);
                p.host_relative = nullptr;
                zwp_relative_pointer_manager_v1_destroy(p.host_relative_manager);
                p.host_relative_manager = nullptr; p.relative_name = 0;
            }
        }
    };
    ~State() {
        remove_seat();
        if (host_relative_manager) zwp_relative_pointer_manager_v1_destroy(host_relative_manager);
        if (registry) wl_registry_destroy(registry);
        focus_changed.reset(); set_cursor.reset(); set_shape.reset();
        rift_cursor_destroy(image);
    }
};

Pointer::Pointer() = default;
Pointer::~Pointer() = default;
bool Pointer::start(wl_display* d, wlr_seat* seat, rift_output* output,
                    std::function<bool(double,double,uint32_t)> begin_drag,
                    std::function<void(double,double)> drag_motion, std::function<void()> end_drag,
                    std::function<bool(double,double,uint32_t)> shell_press,
                    std::function<void()> before_press, std::function<void(wlr_surface*)> on_click,
                    std::function<void(wlr_surface*)> on_hover,
                    std::function<void(wl_seat*)> on_keyboard) {
    auto& p = *(state = std::make_unique<State>());
    p.begin_drag=std::move(begin_drag); p.drag_motion=std::move(drag_motion); p.end_drag=std::move(end_drag);
    p.shell_press = std::move(shell_press);
    p.before_press = std::move(before_press);
    p.on_click = std::move(on_click);
    p.on_hover = std::move(on_hover);
    p.on_keyboard = std::move(on_keyboard);
    p.display = d; p.seat = seat; p.g = output; p.wrapper = rift_parent_surface(output);
    auto* shapes = wlr_cursor_shape_manager_v1_create(d, 1);
    p.image = rift_cursor_create(output);
    if (!p.image || !shapes) return false;
    p.set_cursor.connect<&State::cursor_request>(&seat->events.request_set_cursor, &p);
    p.set_shape.connect<&State::shape_request>(&shapes->events.request_set_shape, &p);
    p.focus_changed.connect<&State::focus_change>(&seat->pointer_state.events.focus_change, &p);
    auto* surface_proxy = reinterpret_cast<wl_proxy*>(p.wrapper);
    auto* remote = wl_proxy_get_display(surface_proxy);
    auto* queue = wl_proxy_get_queue(surface_proxy);
    auto* proxy = static_cast<wl_display*>(wl_proxy_create_wrapper(remote));
    if (!proxy) return false;
    wl_proxy_set_queue(reinterpret_cast<wl_proxy*>(proxy), queue);
    p.registry = wl_display_get_registry(proxy);
    wl_proxy_wrapper_destroy(proxy);
    if (!p.registry) return false;
    wl_registry_add_listener(p.registry, &State::globals, &p);
    // Publish optional child globals before announcing the child socket.
    // Dispatch this one backend queue; never pump another client connection.
    return wl_display_roundtrip_queue(remote, queue) >= 0;
}
void Pointer::refresh() { if (state) state->route(now_ms(), false); }
void Pointer::stop() { state.reset(); }
}
