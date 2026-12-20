#include <wayland-server-core.h>

#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <unistd.h>

#include "nested.hpp"

namespace {
struct DisplayDeleter {
    void operator()(wl_display* display) const noexcept {
        wl_display_destroy_clients(display);
        wl_display_destroy(display);
    }
};
int stop(int, void* display) {
    wl_display_terminate(static_cast<wl_display*>(display));
    return 0;
}
}

int main() {
    // Refuse to guess a compositor or fall back to a physical device.
    const char* parent = std::getenv("WAYLAND_DISPLAY");
    if (!parent || !*parent) {
        std::fputs("rift: start from an existing Wayland desktop (WAYLAND_DISPLAY is unset)\n", stderr);
        return 1;
    }
    std::unique_ptr<wl_display, DisplayDeleter> display{wl_display_create()};
    if (!display) {
        std::fputs("rift: cannot create the child display\n", stderr);
        return 1;
    }
    const std::string socket = "rift-" + std::to_string(getpid());
    if (wl_display_add_socket(display.get(), socket.c_str()) != 0) {
        std::perror("rift: cannot create child socket");
        return 1;
    }
    auto* loop = wl_display_get_event_loop(display.get());
    auto* sigint = wl_event_loop_add_signal(loop, SIGINT, stop, display.get());
    auto* sigterm = wl_event_loop_add_signal(loop, SIGTERM, stop, display.get());
    if (!sigint || !sigterm) {
        if (sigint) wl_event_source_remove(sigint);
        if (sigterm) wl_event_source_remove(sigterm);
        std::fputs("rift: cannot register shutdown signals\n", stderr);
        return 1;
    }
    const bool success = rift::run_nested(display.get(), parent, socket);
    wl_event_source_remove(sigint);
    wl_event_source_remove(sigterm);
    return success ? 0 : 1;
}
