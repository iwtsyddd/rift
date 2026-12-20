#pragma once

#include <string_view>

struct wl_display;

namespace rift {
// Run one output on the named parent; never change the parent's environment.
// Announce the child socket only after the nested output is ready.
bool run_nested(wl_display* server, const char* parent, std::string_view child_socket);
}
