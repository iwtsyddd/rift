#include "nested.hpp"
#include "output.h"
extern "C" {
#include <wlr/types/wlr_data_device.h>
#include <wlr/types/wlr_subcompositor.h>
#include <wlr/types/wlr_xdg_shell.h>
}
#include <cstdio>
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

struct Session {
    explicit Session(wl_display* d) : display(d) {}
    wl_display* display;
    rift_output graphics{};
    wlr_seat* seat{};
    wlr_keyboard* kb{};
    wlr_xdg_toplevel* top{};
    Hook input, keyboard_gone, key, mods;
    Hook new_top, top_gone, commit, map, unmap;
    Hook frame, resize, output_gone, backend_gone;
    bool ok = true;

    void fail(const char* message) {
        std::fprintf(stderr, "rift: %s\n", message);
        ok = false;
        wl_display_terminate(display);
    }
    void focus() {
        if (kb && top && top->base->surface->mapped)
            wlr_seat_keyboard_notify_enter(seat, top->base->surface, kb->keycodes, kb->num_keycodes, &kb->modifiers);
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
    void configure() {
        if (!top || !top->base->initialized || !graphics.output) return;
        int w, h;
        rift_output_size(&graphics, &w, &h);
        if (w > 0 && h > 0) wlr_xdg_toplevel_set_size(top, w, h);
        wlr_xdg_toplevel_set_activated(top, true);
    }
    void on_commit(void*) { if (top->base->initial_commit) configure(); }
    void on_map(void*) { focus(); }
    void on_unmap(void*) { wlr_seat_keyboard_notify_clear_focus(seat); }
    void on_top_gone(void*) {
        map.reset(); unmap.reset(); commit.reset(); top_gone.reset(); top = nullptr;
    }
    void on_top(void* p) {
        auto* candidate = static_cast<wlr_xdg_toplevel*>(p);
        if (top) { wlr_xdg_toplevel_send_close(candidate); return; }
        top = candidate;
        if (!rift_output_attach(&graphics, top->base)) { fail("cannot create window scene"); return; }
        auto& surface = top->base->surface->events;
        map.connect<&Session::on_map>(&surface.map, this);
        unmap.connect<&Session::on_unmap>(&surface.unmap, this);
        commit.connect<&Session::on_commit>(&surface.commit, this);
        top_gone.connect<&Session::on_top_gone>(&top->events.destroy, this);
    }
    void on_frame(void*) { if (!rift_output_frame(&graphics)) fail("cannot present nested frame"); }
    void on_resize(void* p) {
        if (!rift_output_resize(&graphics, p)) { fail("parent resize failed"); return; }
        configure();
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
}

bool rift::run_nested(wl_display* server, const char*, std::string_view child_socket) {
    Session session(server);
    if (session.run(child_socket)) return true;
    std::fputs("rift: nested Wayland session failed\n", stderr);
    return false;
}
