#pragma once
#include <glib.h>
#include <memory>
#include <string>

namespace rift {
// Apply only per-child changes. Nested sessions preserve the parent's session
// type; native sessions are entered from a text VT but start Wayland clients.
template<class F> void child_environment(const std::string& display, bool native, bool qt_disable_window_decoration, F change) {
    for (const char* key : {"DISPLAY", "WAYLAND_SOCKET", "XDG_ACTIVATION_TOKEN", "DESKTOP_STARTUP_ID"})
        change(key, nullptr);
    change("WAYLAND_DISPLAY", display.c_str());
    if (native) change("XDG_SESSION_TYPE", "wayland");
    if (qt_disable_window_decoration) change("QT_WAYLAND_DISABLE_WINDOWDECORATION", "1");
}

inline auto spawn_environment(const std::string& display, bool native, bool qt_disable_window_decoration) {
    gchar** vars = g_get_environ();
    child_environment(display, native, qt_disable_window_decoration, [&](const char* key, const char* value) {
        vars = value ? g_environ_setenv(vars, key, value, true) : g_environ_unsetenv(vars, key);
    });
    return std::unique_ptr<gchar*, decltype(&g_strfreev)>(vars, g_strfreev);
}
}
