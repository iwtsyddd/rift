#include "nested_session.hpp"
#include "nested.hpp"
#include <spawn.h>
#include <sys/wait.h>

namespace rift::nested {

void Session::spawn_command(const rift::Argv& command) {
    const char* exe = command.front().c_str();
    std::vector<char*> argv;
    for (const auto& a : command) argv.push_back(const_cast<char*>(a.c_str()));
    argv.push_back(nullptr);
    std::string display_var = "WAYLAND_DISPLAY=" + socket_name;
    std::vector<char*> env;
    for (auto v = environ; *v; ++v) {
        std::string_view item(*v);
        if (!item.starts_with("WAYLAND_DISPLAY=") && !item.starts_with("WAYLAND_SOCKET=") &&
            !item.starts_with("DISPLAY=") && !item.starts_with("XDG_ACTIVATION_TOKEN=") &&
            !item.starts_with("DESKTOP_STARTUP_ID=")) env.push_back(*v);
    }
    env.push_back(display_var.data());
    env.push_back(nullptr);
    // Wayland's signal sources block signals in the compositor thread.
    posix_spawnattr_t attr;
    int err = posix_spawnattr_init(&attr);
    if (!err) {
        sigset_t empty;
        sigemptyset(&empty);
        err = posix_spawnattr_setsigmask(&attr, &empty);
        if (!err) err = posix_spawnattr_setflags(&attr, POSIX_SPAWN_SETSIGMASK);
        pid_t pid{};
        if (!err) err = posix_spawnp(&pid, exe, nullptr, &attr, argv.data(), env.data());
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
    wl_display_terminate(display);
}

void Session::on_frame(void*) {
    const auto now = Window::Clock::now();
    bool again = animate_launcher(now);
    again |= animate_ghosts(now);
    for (auto& win : windows) again |= win.animate(now);
    if (!rift_output_frame(&graphics)) { fail("cannot present nested frame"); return; }
    pointer.refresh();
    if (again) rift_schedule_frame(&graphics);
}

void Session::on_resize(void* p) {
    drag.reset();
    if (!rift_output_resize(&graphics, p)) { fail("parent resize failed"); return; }
    arrange();
    if(quick && !paint_quick())close_quick();
    if (launcher.visible && !paint_launcher()) close_launcher();
    focus();
}

void Session::on_output_gone(void*) {
    graphics.output = nullptr;
    pointer.stop();
    frame.reset(); resize.reset(); output_gone.reset();
    wl_display_terminate(display);
}

void Session::on_backend_gone(void*) {
    pointer.stop();
    backend_gone.reset(); graphics.backend = nullptr;
    wl_display_terminate(display);
}

bool Session::run(std::string_view socket) {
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
    if (!rift_output_init(&graphics, display, rift::renderer_name(settings.renderer))) return false;
    backend_gone.connect<&Session::on_backend_gone>(graphics.backend_destroy, this);
    auto* shell = wlr_xdg_shell_create(display, 3);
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
    frame.connect<&Session::on_frame>(graphics.frame, this);
    resize.connect<&Session::on_resize>(graphics.request_state, this);
    output_gone.connect<&Session::on_output_gone>(graphics.destroy, this);
    if (!pointer.start(display, seat, &graphics,
                       [this](double x,double y,uint32_t b){return start_drag(x,y,b);},
                       [this](double x,double y){drag_motion(x,y);}, [this]{drag.reset();},
                       [this](double x,double y,uint32_t b){return shell_press(x,y,b);},
                       [this]{ publish_for_mouse(); },
                       [this](wlr_surface* s){ if (!launcher.visible && !quick) select_surface(s); },
                       [this](wlr_surface* s){
                           if (bindings.focus_follows_mouse && focus_available()) select_surface(s);
                       },
                       [this](wl_seat* parent_seat){ set_host_keyboard(parent_seat); })) return false;
    std::printf("WAYLAND_DISPLAY=%.*s\n", static_cast<int>(socket.size()), socket.data());
    std::fflush(stdout);
    wl_display_run(display);
    return ok;
}

Session::~Session() {
    cancel_theme_reload();
    if (widget_events) wl_event_source_remove(widget_events);
    if (child_signal) wl_event_source_remove(child_signal);
    pointer.stop();
    wl_display_destroy_clients(display);
    // Tear down the server-owned graphics while callback storage still exists.
    remove_ghosts();
    rift_output_finish(&graphics);
}

} // namespace rift::nested

bool rift::run_nested(wl_display* server, const char*, std::string_view child_socket) {
    nested::Session session(server);
    if (session.run(child_socket)) return true;
    std::fputs("rift: nested Wayland session failed\n", stderr);
    return false;
}
