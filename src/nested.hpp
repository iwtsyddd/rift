#pragma once

#include <string_view>

struct wl_display;

namespace rift {
// One nested output by default, or an explicitly requested local seat.
// Announce the child socket only after the nested output is ready.
bool run_session(wl_display* server, bool native, std::string_view child_socket);
}
