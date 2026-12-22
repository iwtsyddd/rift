#include "nested_session.hpp"
#include "screenshot.h"
#include "child_environment.hpp"
#include "session_stats.h"
#include "lifecycle.hpp"
#include "nested.hpp"
#include "scroll_stats.h"
#include <spawn.h>
#include <sys/wait.h>

namespace rift::nested {

void Session::spawn_command(const rift::Argv& command) {
    const char* exe = command.front().c_str();
    std::vector<char*> argv;
    for (const auto& a : command) argv.push_back(const_cast<char*>(a.c_str()));
    argv.push_back(nullptr);
    auto env = rift::spawn_environment(socket_name, graphics.native, settings.qt_disable_window_decoration);
    // Wayland's signal sources block signals in the compositor thread.
    posix_spawnattr_t attr;
    int err = posix_spawnattr_init(&attr);
    if (!err) {
        sigset_t empty;
        sigemptyset(&empty);
        err = posix_spawnattr_setsigmask(&attr, &empty);
        if (!err) err = posix_spawnattr_setflags(&attr, POSIX_SPAWN_SETSIGMASK);
        pid_t pid{};
        if (!err) err = posix_spawnp(&pid, exe, nullptr, &attr, argv.data(), env.get());
        if (!err) children.push_back(pid);
        posix_spawnattr_destroy(&attr);
    }
    if (err) std::fprintf(stderr, "rift: cannot launch %s: %s\n", exe, std::strerror(err));
}

int Session::reap(int, void* data) {
    auto& self = *static_cast<Session*>(data);
    std::erase_if(self.children, [](pid_t pid) { return waitpid(pid, nullptr, WNOHANG) == pid; });
    return 0;
}

void Session::fail(const char* message) {
    std::fprintf(stderr, "rift: %s\n", message);
    ok = false;
    rift::lifecycle("exit reason=session-error");
    wl_display_terminate(display);
}

int Session::recover_present(void* data) {
    auto& s=*static_cast<Session*>(data);
    // DRM master may have been revoked one event before the seat signal.
    // Wait for activation in that case, never try to acquire master ourselves.
    if (!s.graphics.output || !rift_native_active(&s.graphics) || !rift_native_owns_vt()) return 0;
    s.await_seat=false;
    rift_damage_all(&s.graphics);
    return 0;
}

void Session::on_frame(void*) {
    if (await_seat || !rift_native_active(&graphics)) return;
    if (graphics.scroll_stats) rift_trace(graphics.scroll_stats,RIFT_T_FRAME,0,0,0,0);
    const auto now = Window::Clock::now();
    bool again = animate_launcher(now);
    if(toast_animating)again |= tick_notices(now);
    again |= animate_ghosts(now);
    for (auto& win : windows) again |= win.animate(now);
    refresh_tile_drop();
    if (!rift_output_frame(&graphics)) {
        if (graphics.native && graphics.present_rejected && !present_retry && present_timer) {
            await_seat=present_retry=true;
            std::fputs("rift: native presentation rejected; waiting for the seat before retry\n",stderr);
            if (wl_event_source_timer_update(present_timer,150)==0) return;
        }
        fail("cannot present output frame"); return;
    }
    present_retry=false;
    pointer.refresh();
    if (again) {
        if(graphics.scroll_stats) rift_trace(graphics.scroll_stats,RIFT_T_ANIMATION,0,0,0,0);
        rift_schedule_frame(&graphics);
    }
}

void Session::on_resize(void* p) {
    rift_shot_cancel_pending(&graphics);
    cancel_drag();
    if (!rift_output_resize(&graphics, p)) { fail("output state change failed"); return; }
    arrange();
    paint_notices();
    if(quick && !paint_quick())close_quick();
    if (launcher.visible && !paint_launcher()) close_launcher();
    focus();
}

void Session::bind_output_hooks() {
    frame.connect<&Session::on_frame>(graphics.frame, this);
    resize.connect<&Session::on_resize>(graphics.request_state, this);
    output_gone.connect<&Session::on_output_gone>(graphics.destroy, this);
}

void Session::on_pending_output_gone(void*) {
    pending_output_gone.reset();
    pending_output=nullptr;
}

bool Session::try_native_rebind() {
    if (shutting_down || !pending_output || graphics.output ||
        !rift_native_active(&graphics) || !rift_native_owns_vt()) return false;
    auto* out=pending_output;
    on_pending_output_gone(nullptr);
    if (!rift_output_rebind(&graphics,display,out)) {
        std::fputs("rift: replacement output could not be enabled; waiting for a usable connector\n",stderr);
        return false;
    }
    bind_output_hooks();
    rift::lifecycle("output restored");
    arrange(false);
    // Panel pixels can survive detach, but the notification texture cannot.
    // Rebuild its geometry and hit map even for an identically sized connector.
    toast_dirty=true;
    paint_notices();
    resume_native_output();
    return true;
}

void Session::on_native_output(void* data) {
    auto* out=static_cast<wlr_output*>(data);
    if (shutting_down || graphics.output) return;
    if (pending_output && pending_output!=out) return;
    pending_output=out;
    pending_output_gone.connect<&Session::on_pending_output_gone>(rift_output_destroy_signal(out),this);
    try_native_rebind();
}

void Session::on_output_gone(void*) {
    frame.reset(); resize.reset(); output_gone.reset();
    // Drop the output pointer first: any cancellation/overlay cleanup
    // below must not touch the renderer's retired wlr_scene_output.
    rift_output_detach(&graphics);
    toast_dirty=true;toast_animating=false;
    toast_ids.clear();toast_cards.clear();toast_radii.clear();toast_hits.clear();tray_menu_hits.clear();
    tray_menu_box={};tray_menu_hover.reset();
    std::erase_if(toast_models,[&](auto& n){
        return std::ranges::find(notices.list(),n.id,&eidos::Notice::id)==notices.list().end();
    });
    toast_periods.clear();
    if (shutting_down) return;
    if (!graphics.native) {
        rift::lifecycle("exit reason=output-destroyed");
        pointer.stop();
        wl_display_terminate(display);
        return;
    }
    rift::lifecycle("output detached; waiting for native connector");
    await_seat=true;
    present_retry=false;
    if (present_timer) wl_event_source_timer_update(present_timer,0);
    pointer.native_active(false);
    lose_host_keyboard_focus();
    cancel_drag();
    remove_ghosts();
    close_quick();
    close_launcher();
}

void Session::on_backend_gone(void*) {
    backend_gone.reset(); graphics.backend=nullptr;
    native_output_added.reset();
    on_pending_output_gone(nullptr);
    if (shutting_down) return;
    rift::lifecycle("exit reason=backend-destroyed");
    pointer.stop();
    if (graphics.native) fail("native graphics backend was removed");
    else wl_display_terminate(display);
}

bool Session::run(bool native, std::string_view socket) {
    socket_name = socket;
    load_bindings(true);
    if (const char* mod = std::getenv("RIFT_MOD")) {
        if (std::string_view(mod) == "alt") binding_mod = WLR_MODIFIER_ALT;
        else if (std::string_view(mod) == "super") binding_mod = WLR_MODIFIER_LOGO;
        else { std::fputs("rift: RIFT_MOD must be super or alt\n", stderr); return false; }
    }
    child_signal = wl_event_loop_add_signal(wl_display_get_event_loop(display), SIGCHLD, reap, this);
    if (!child_signal) return false;
    std::string warning;
    settings = rift::load_runtime_config(warning);
    if (!warning.empty())
        std::fprintf(stderr, "rift: %s (using defaults for invalid settings)\n", warning.c_str());
    if (const char* renderer = std::getenv("RIFT_RENDERER"); renderer && *renderer) {
        auto parsed = rift::parse_renderer(renderer);
        if (!parsed) {
            std::fprintf(stderr, "rift: unknown RIFT_RENDERER '%s' (expected pixman or vulkan)\n", renderer);
            return false;
        }
        settings.renderer = *parsed;
    }
    if (!rift_output_init(&graphics, display, rift::renderer_name(settings.renderer), native)) return false;
    backend_gone.connect<&Session::on_backend_gone>(graphics.backend_destroy, this);
    if (const char* trace = std::getenv("RIFT_TRACE_WINDOWS"); trace && std::string_view(trace) == "1")
        window_trace_left = 256;
    auto* shell = wlr_xdg_shell_create(display, 5);
    seat = wlr_seat_create(display, "rift-seat");
    auto* dm = wlr_xdg_decoration_manager_v1_create(display);
    if (!shell || !seat || !dm || !wlr_compositor_create(display, 6, graphics.renderer) ||
        !wlr_subcompositor_create(display) || !wlr_data_device_manager_create(display)) return false;
    request_selection.connect<&Session::set_selection>(&seat->events.request_set_selection,this);
    new_decoration.connect<&Session::on_decoration>(&dm->events.new_toplevel_decoration, this);
    new_top.connect<&Session::on_top>(&shell->events.new_toplevel, this);
    new_popup.connect<&Session::on_popup>(&shell->events.new_popup, this);
    if (!rift_output_start(&graphics, display)) return false;
    if (!update_panel(style)) return false;
    reload_theme(true);
    const char* trust = std::getenv("RIFT_TRUST_PYTHON_WIDGETS");
    if (widget_service.start(rift::config_path("widgets.lua"),"/sys/class",trust && std::string_view(trust)=="1"))
        widget_events = wl_event_loop_add_fd(wl_display_get_event_loop(display),widget_service.fd(),
                                            WL_EVENT_READABLE,widgets_ready,this);
    if (!widget_events) std::fputs("rift: status widgets unavailable\n",stderr);
    const char* bus_mode=std::getenv("RIFT_EIDOS_BUS");
    if (bus_mode ? std::string_view(bus_mode)=="1" : native) {
        auto* loop=wl_display_get_event_loop(display);
        desktop_bus.start(loop,[this,loop](sd_bus* bus){
            if(bus) {
                tray.start(bus,[this]{refresh_status();paint_notices();});
                notices.start(bus,loop,[this]{sync_notices();});
                return;
            }
            notices.stop();tray.stop();
            // The new broker may reuse unique names and action IDs. Nothing
            // from the old broker may remain visible or clickable.
            toast_models.clear();toast_periods.clear();toast_ids.clear();
            toast_cards.clear();toast_radii.clear();toast_hits.clear();tray_menu_hits.clear();
            tray_menu_box={};tray_menu_hover.reset();
            toast_animating=false;toast_dirty=true;panel_targets.tray.clear();
            if(shutting_down)return;
            if(graphics.toast)rift_output_toast(&graphics,nullptr,0,0,0,0);
            refresh_status();
        });
    }
    bind_output_hooks();
    if (native) native_output_added.connect<&Session::on_native_output>(graphics.output_added,this);
    if (!pointer.start(display, seat, &graphics,
                       [this](double x,double y,uint32_t b){return start_drag(x,y,b);},
                       [this](double x,double y){drag_motion(x,y);}, [this](bool commit,double x,double y){finish_drag(commit,x,y);},
                       [this](double x,double y){return resize_cursor(x,y);},
                       [this](double x,double y,uint32_t b){return shell_press(x,y,b);},
                       [this](double x,double y){return notice_hover(x,y);},
                       [this]{ publish_for_mouse(); },
                       [this](wlr_surface* s){ if (!launcher.visible && !quick) select_surface(s); },
                       [this](wlr_surface* s){
                           if (bindings.focus_follows_mouse && focus_available()) select_surface(s);
                       },
                       [this](wl_seat* parent_seat){ set_host_keyboard(parent_seat); })) return false;
    if (native) {
        present_timer=wl_event_loop_add_timer(wl_display_get_event_loop(display),recover_present,this);
        if (!present_timer) return false;
        native_keys.set_repeat(style.keyboard);
        if (!native_keys.init(settings.xkb_layout.c_str(), settings.xkb_options.c_str(),
                              [this](auto* kb) { use_native_keyboard(kb); },
                              [this] { sync_native_focus(); })) {
            std::fputs("rift: invalid native XKB configuration or keyboard initialization failed\n", stderr);
            return false;
        }
        device_added.connect<&Session::on_native_device>(graphics.input_added, this);
        input_gone.connect<&Session::on_input_gone>(graphics.input_destroy, this);
        seat_activation.connect<&Session::on_native_activation>(graphics.activation, this);
        if (!rift_native_start_input(&graphics) || !ok) {
            std::fputs("rift: cannot start libinput on this seat\n", stderr);
            return false;
        }
        // libinput emits existing devices synchronously during backend start.
        // Do not leave someone on a newly modeset output without an exit key.
        if (!kb) {
            std::fputs("rift: no usable keyboard on this seat; leaving native session\n", stderr);
            return false;
        }
    }
    if (!rift_stats_init(display,rift::renderer_name(settings.renderer))) return false;
    std::printf("WAYLAND_DISPLAY=%.*s\n", static_cast<int>(socket.size()), socket.data());
    std::fflush(stdout);
    rift::lifecycle(native ? "running backend=drm" : "running backend=wayland");
    wl_display_run(display);
    rift::lifecycle("event-loop-stopped");
    return ok;
}

Session::~Session() {
    cancel_key_repeat();
    if (key_repeat_timer) { wl_event_source_remove(key_repeat_timer); key_repeat_timer = nullptr; }
    shutting_down = true;
    if (present_timer) wl_event_source_remove(present_timer);
    device_added.reset(); seat_activation.reset(); input_gone.reset();
    native_output_added.reset(); on_pending_output_gone(nullptr);
    frame.reset(); resize.reset(); output_gone.reset();
    native_keys.stop();
    cancel_theme_reload();
    desktop_bus.close();notices.stop();tray.stop();
    if (launcher_events) wl_event_source_remove(launcher_events);
    launcher.cancel_snapshot();
    if (widget_events) wl_event_source_remove(widget_events);
    if (child_signal) wl_event_source_remove(child_signal);
    pointer.stop();
    wl_display_destroy_clients(display);
    // Tear down the server-owned graphics while callback storage still exists.
    remove_ghosts();
    rift_output_finish(&graphics);
}

} // namespace rift::nested

bool rift::run_session(wl_display* server, bool native, std::string_view child_socket) {
    nested::Session session(server);
    if (session.run(native, child_socket)) return true;
    std::fprintf(stderr, "rift: %s session failed\n", native ? "native" : "nested Wayland");
    return false;
}
