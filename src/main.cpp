#include <wayland-server-core.h>

#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <string_view>
#include <unistd.h>

#include "nested.hpp"
#include "native_backend.h"
#include "bindings.hpp"
#include "effect.h"
#include "session_stats.h"
#include "lifecycle.hpp"

namespace {
struct DisplayDeleter {
    void operator()(wl_display* display) const noexcept {
        wl_display_destroy_clients(display);
        wl_display_destroy(display);
    }
};
int stop(int sig, void* display) {
    rift::lifecycle(sig==SIGINT ? "exit reason=sigint" : "exit reason=sigterm");
    wl_display_terminate(static_cast<wl_display*>(display));
    return 0;
}
}

int main(int argc, char** argv) {
    if (argc == 2 && std::string_view(argv[1]) == "--internal-bake-effect") return rift_effect_worker();
    if (argc == 2 && std::string_view(argv[1]) == "--version") {
        std::puts("rift " RIFT_VERSION);
        return 0;
    }
    if (argc==2 && std::string_view(argv[1])=="--stats") return rift_stats_query();
    const bool native = argc == 2 && std::string_view(argv[1]) == "--native";
    if (argc != 1 && !native) {
        if (argc != 2 || std::string_view(argv[1]) != "--list-bindings") {
            std::fputs("usage: rift [--native | --version | --stats | --list-bindings]\n", stderr);
            return 2;
        }
        // Resolve what a fresh process would load. This is not a live IPC endpoint.
        rift::Bindings bindings;
        std::string error;
        if (!rift::load_bindings_file(bindings, error)) {
            std::fprintf(stderr, "rift: invalid bindings: %s\n", error.c_str());
            return 1;
        }
        if (const char* mod = std::getenv("RIFT_MOD")) {
            if (std::string_view(mod) == "alt") bindings.alt = true;
            else if (std::string_view(mod) == "super") bindings.alt = false;
            else { std::fputs("rift: RIFT_MOD must be super or alt\n", stderr); return 1; }
        }
        std::printf("modifier = %s\n", bindings.alt ? "alt" : "super");
        std::printf("focus_follows_mouse = %s\nterminal_command = %s\n",
            bindings.focus_follows_mouse ? "true" : "false",rift::quote_command(bindings.terminal_argv()).c_str());
        for (size_t i = 0; i < rift::commands.size(); ++i) {
            const auto& c = rift::commands[i];
            std::printf("\n# %s\n%s = ", c.help.data(), c.name.data());
            if (bindings.keys[i].empty()) std::fputs("none", stdout);
            for (size_t j = 0; j < bindings.keys[i].size(); ++j) {
                std::printf("%s%s", j ? ", " : "", rift::chord_name(bindings.keys[i][j]).c_str());
            }
            std::putchar('\n');
        }
        for (const auto& app_id : bindings.float_app_ids)
            std::printf("float = %s\n", app_id.c_str());
        for (const auto& exec : bindings.custom)
            std::printf("exec %s = %s\n", rift::chord_name(exec.chord).c_str(), rift::quote_command(exec.argv).c_str());
        std::puts("\n# Inside search: type, BackSpace, Up/Down, Return/KP_Enter, Escape. "
                  "These are modal editing controls, not global shortcuts.");
        return 0;
    }
    // Refuse to guess a compositor or fall back to a physical device.
    const char* parent = std::getenv("WAYLAND_DISPLAY");
    if (native && !rift_native_preflight()) return 1;
    if (!native && (!parent || !*parent)) {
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
    const bool success = rift::run_session(display.get(), native, socket);
    wl_event_source_remove(sigint);
    wl_event_source_remove(sigterm);
    return success ? 0 : 1;
}
