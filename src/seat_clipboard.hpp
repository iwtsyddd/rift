#pragma once
#include <string_view>
struct wlr_seat;
struct wl_display;

namespace rift {
// Owns only the regular clipboard on the supplied seat. Never contacts the
// parent compositor, starts a helper, types keys, or touches primary selection.
bool copy_text(wl_display*,wlr_seat*,std::string_view);
}
