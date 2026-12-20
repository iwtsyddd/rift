#include "nested.hpp"
#include "layout.hpp"
#include "output.h"
extern "C" {
#include <wlr/types/wlr_data_device.h>
#include <wlr/types/wlr_subcompositor.h>
#include <wlr/types/wlr_xdg_shell.h>
}
#include <algorithm>
#include <cstdio>
#include <list>
#include <string>
#include <type_traits>

namespace {
struct Hook {
    wl_listener listener{};
    void* owner{};
    Hook() { wl_list_init(&listener.link); }
    Hook(const Hook&) = delete;
    Hook& operator=(const Hook&) = delete;
    void reset() { wl_list_remove(&listener.link); wl_list_init(&listener.link); }
    ~Hook() { reset(); }
    template<auto Method, class T> void connect(wl_signal* signal, T* object) {
        reset();
        owner = object;
        listener.notify = [](wl_listener* node, void* data) {
            auto* hook = reinterpret_cast<Hook*>(node);
            (static_cast<T*>(hook->owner)->*Method)(data);
        };
        wl_signal_add(signal, &listener);
    }
};
static_assert(std::is_standard_layout_v<Hook> && offsetof(Hook, listener) == 0);

struct Session;
struct Window {
    Session& session;
    rift::WindowId id;
    wlr_xdg_toplevel* top;
    rift_window_scene scene{};
    std::string title, app_id;
    bool mapped{};
    rift::WindowSpec spec;
    std::optional<rift::Rect> tile;
    Hook gone, commit, map, unmap, set_title, set_app_id, maximize, fullscreen;

    Window(Session& session, rift::WindowId id, wlr_xdg_toplevel* top)
        : session(session), id(id), top(top), spec{id} {}
    void on_title(void*) { title = top->title ? top->title : ""; }
    void on_app_id(void*) { app_id = top->app_id ? top->app_id : ""; }
    void on_state_request(void*) {
        // We implement tiling only. Still answer maximize/fullscreen requests.
        if (top->base->initialized) wlr_xdg_surface_schedule_configure(top->base);
    }
    void attach();
    void place();
    void on_commit(void*);
    void on_map(void*);
    void on_unmap(void*);
    void on_destroy(void*);
};

struct Popup {
    Session& session;
    wlr_xdg_popup* popup;
    Hook commit, gone, tree_gone;
    Popup(Session& s, wlr_xdg_popup* p) : session(s), popup(p) {}
    void on_commit(void*) {
        if (popup->base->initial_commit) wlr_xdg_surface_schedule_configure(popup->base);
    }
    void on_tree_gone(void*) {
        popup->base->data = nullptr;
        tree_gone.reset();
    }
    void on_destroy(void*);
};

struct Session {
    explicit Session(wl_display* d) : display(d) {}
    wl_display* display;
    rift_output graphics{};
    wlr_seat* seat{};
    wlr_keyboard* kb{};
    std::list<Window> windows; // Stable object addresses and opening order across unmap/remap.
    std::list<Popup> popups;
    rift::WindowId next_id = 1;
    Window* active{};
    rift::PanelReserve reserve{}; // No panel yet. Layout already consumes the shared contract.
    Hook input, keyboard_gone, key, mods;
    Hook new_top, new_popup;
    Hook frame, resize, output_gone, backend_gone;
    bool ok = true;

    void fail(const char* message) {
        std::fprintf(stderr, "rift: %s\n", message);
        ok = false;
        wl_display_terminate(display);
    }
    void focus() {
        auto* surface = active && active->mapped && active->tile ? active->top->base->surface : nullptr;
        if (!surface) wlr_seat_keyboard_notify_clear_focus(seat);
        else if (kb && seat->keyboard_state.focused_surface != surface)
            wlr_seat_keyboard_notify_enter(seat, surface, kb->keycodes, kb->num_keycodes, &kb->modifiers);
    }
    void on_key(void* p) {
        auto* e = static_cast<wlr_keyboard_key_event*>(p);
        wlr_seat_keyboard_notify_key(seat, e->time_msec, e->keycode, e->state);
    }
    void on_modifiers(void*) { wlr_seat_keyboard_notify_modifiers(seat, &kb->modifiers); }
    void on_keyboard_gone(void*) {
        keyboard_gone.reset(); key.reset(); mods.reset();
        kb = nullptr;
        wlr_seat_set_keyboard(seat, nullptr);
        wlr_seat_set_capabilities(seat, 0);
    }
    void on_input(void* p) {
        auto* dev = static_cast<wlr_input_device*>(p);
        if (dev->type != WLR_INPUT_DEVICE_KEYBOARD || kb) return;
        kb = wlr_keyboard_from_input_device(dev);
        // A nested seat can announce its keyboard before sending a usable map.
        // Do not expose NO_KEYMAP to clients: install the local XKB rules default
        // only if needed. wlroots forwards any later host keymap through the seat.
        if (!kb->keymap) {
            auto* context = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
            auto* keymap = context ? xkb_keymap_new_from_names(
                context, nullptr, XKB_KEYMAP_COMPILE_NO_FLAGS) : nullptr;
            const bool mapped = keymap && wlr_keyboard_set_keymap(kb, keymap);
            if (keymap) xkb_keymap_unref(keymap);
            if (context) xkb_context_unref(context);
            if (!mapped) {
                kb = nullptr;
                std::fputs("rift: unable to load a keyboard keymap\n", stderr);
                return;
            }
        }
        wlr_seat_set_keyboard(seat, kb);
        wlr_seat_set_capabilities(seat, WL_SEAT_CAPABILITY_KEYBOARD);
        key.connect<&Session::on_key>(&kb->events.key, this);
        mods.connect<&Session::on_modifiers>(&kb->events.modifiers, this);
        keyboard_gone.connect<&Session::on_keyboard_gone>(&dev->events.destroy, this);
        focus();
    }
    // A first configure can offer a tile, but cannot take space/focus from a
    // real client until the newcomer commits content and maps.
    std::vector<rift::Placement> placements(Window* preview = nullptr) {
        int width = 0, height = 0;
        if (graphics.output) rift_output_size(&graphics, &width, &height);
        std::vector<rift::WindowSpec> specs;
        for (auto& win : windows)
            if (win.mapped || &win == preview) specs.push_back(win.spec);
        const auto* selected = preview ? preview : active;
        return rift::calculate_layout({width, height}, reserve, specs,
                    selected ? std::optional{selected->id} : std::nullopt);
    }
    void arrange() {
        auto layout = placements();
        auto it = layout.begin();
        for (auto& win : windows) {
            if (!win.mapped) continue;
            const auto next = (it++)->rect;
            if (next != win.tile) {
                win.tile = next;
                win.place(); // Clip the currently committed content immediately.
                if (next && (next->width != win.top->scheduled.width ||
                             next->height != win.top->scheduled.height))
                    wlr_xdg_toplevel_set_size(win.top, next->width, next->height);
            }
            const bool activated = active == &win;
            if (win.top->scheduled.activated != activated)
                wlr_xdg_toplevel_set_activated(win.top, activated);
        }
    }
    void on_top(void* p) {
        auto* top = static_cast<wlr_xdg_toplevel*>(p);
        auto& win = windows.emplace_back(*this, next_id++, top);
        win.attach();
    }
    void on_popup(void* p) {
        auto* popup = static_cast<wlr_xdg_popup*>(p);
        auto* parent = popup->parent ? wlr_xdg_surface_try_from_wlr_surface(popup->parent) : nullptr;
        if (!parent || !parent->data) { wlr_xdg_popup_destroy(popup); return; }
        auto* tree = rift_popup_create(static_cast<wlr_scene_tree*>(parent->data), popup->base);
        if (!tree) { fail("cannot create popup scene"); return; }
        auto& child = popups.emplace_back(*this, popup);
        popup->base->data = tree; // A nested popup can find this parent's geometry origin.
        child.tree_gone.connect<&Popup::on_tree_gone>(rift_tree_destroy_signal(tree), &child);
        child.gone.connect<&Popup::on_destroy>(&popup->events.destroy, &child);
        child.commit.connect<&Popup::on_commit>(&popup->base->surface->events.commit, &child);
    }
    void on_frame(void*) { if (!rift_output_frame(&graphics)) fail("cannot present nested frame"); }
    void on_resize(void* p) {
        if (!rift_output_resize(&graphics, p)) { fail("parent resize failed"); return; }
        arrange();
        focus();
    }
    void on_output_gone(void*) {
        frame.reset(); resize.reset(); output_gone.reset(); graphics.output = nullptr;
        wl_display_terminate(display);
    }
    void on_backend_gone(void*) {
        input.reset(); backend_gone.reset(); graphics.backend = nullptr;
        wl_display_terminate(display);
    }
    bool run(std::string_view socket) {
        if (!rift_output_init(&graphics, display)) return false;
        backend_gone.connect<&Session::on_backend_gone>(graphics.backend_destroy, this);
        auto* shell = wlr_xdg_shell_create(display, 3);
        seat = wlr_seat_create(display, "rift-seat");
        if (!shell || !seat || !wlr_compositor_create(display, 6, graphics.renderer) ||
            !wlr_subcompositor_create(display) || !wlr_data_device_manager_create(display)) return false;
        new_top.connect<&Session::on_top>(&shell->events.new_toplevel, this);
        new_popup.connect<&Session::on_popup>(&shell->events.new_popup, this);
        input.connect<&Session::on_input>(graphics.input, this);
        if (!rift_output_start(&graphics, display)) return false;
        frame.connect<&Session::on_frame>(graphics.frame, this);
        resize.connect<&Session::on_resize>(graphics.request_state, this);
        output_gone.connect<&Session::on_output_gone>(graphics.destroy, this);
        std::printf("WAYLAND_DISPLAY=%.*s\n", static_cast<int>(socket.size()), socket.data());
        std::fflush(stdout);
        wl_display_run(display);
        return ok;
    }
    ~Session() {
        wl_display_destroy_clients(display);
        // Tear down the server-owned graphics while callback storage still exists.
        rift_output_finish(&graphics);
    }
};

void Window::attach() {
    auto* xdg = top->base;
    gone.connect<&Window::on_destroy>(&top->events.destroy, this);
    if (!rift_window_create(&session.graphics, xdg, &scene)) {
        session.fail("cannot create window scene");
        return;
    }
    xdg->data = scene.root;
    map.connect<&Window::on_map>(&xdg->surface->events.map, this);
    unmap.connect<&Window::on_unmap>(&xdg->surface->events.unmap, this);
    commit.connect<&Window::on_commit>(&xdg->surface->events.commit, this);
    set_title.connect<&Window::on_title>(&top->events.set_title, this);
    set_app_id.connect<&Window::on_app_id>(&top->events.set_app_id, this);
    maximize.connect<&Window::on_state_request>(&top->events.request_maximize, this);
    fullscreen.connect<&Window::on_state_request>(&top->events.request_fullscreen, this);
    on_title(nullptr);
    on_app_id(nullptr);
}
void Window::place() {
    const auto r = tile.value_or(rift::Rect{});
    rift_window_place(&scene, top->base, tile.has_value(), r.x, r.y, r.width, r.height);
}
void Window::on_commit(void*) {
    const bool min_changed = spec.min_width != top->current.min_width ||
                             spec.min_height != top->current.min_height;
    spec = {id, top->current.min_width, top->current.min_height};
    if (top->base->initial_commit) {
        for (const auto& p : session.placements(this)) {
            if (p.id == id && p.rect) wlr_xdg_toplevel_set_size(top, p.rect->width, p.rect->height);
        }
        // Also send an initial configure for an empty work area.
        wlr_xdg_surface_schedule_configure(top->base);
    } else if (mapped) {
        if (min_changed) session.arrange();
        // Window geometry may change on commit even when tile size did not.
        // ACK alone does not reach this path or replace the displayed buffer.
        place();
    }
}
void Window::on_map(void*) {
    mapped = true;
    session.active = this;
    session.arrange();
    session.focus();
}
void Window::on_unmap(void*) {
    mapped = false;
    tile.reset();
    place();
    if (session.active == this) {
        session.active = nullptr;
        for (auto& win : session.windows)
            if (win.mapped) session.active = &win;
    }
    session.arrange();
    session.focus();
}
void Window::on_destroy(void*) {
    if (mapped) on_unmap(nullptr);
    top->base->data = nullptr;
    rift_window_destroy(&scene);
    auto& ws = session.windows;
    ws.erase(std::find_if(ws.begin(), ws.end(), [this](const Window& w) { return &w == this; }));
}
void Popup::on_destroy(void*) {
    popup->base->data = nullptr;
    auto& ps = session.popups;
    ps.erase(std::find_if(ps.begin(), ps.end(), [this](const Popup& p) { return &p == this; }));
}

}

bool rift::run_nested(wl_display* server, const char*, std::string_view child_socket) {
    Session session(server);
    if (session.run(child_socket)) return true;
    std::fputs("rift: nested Wayland session failed\n", stderr);
    return false;
}
