#pragma once
#include <stdbool.h>
struct wl_event_loop;
struct rift_output;
struct wlr_output;
struct wlr_output_state;
#ifdef __cplusplus
extern "C" {
#endif
/* No seat/device access: reject a graphical session, SSH, a pseudoterminal,
 * a background job or an inactive VT before asking the session broker. */
bool rift_native_preflight(void);
bool rift_native_backends(struct rift_output *, struct wl_event_loop *);
bool rift_native_set_mode(struct wlr_output *, struct wlr_output_state *);
bool rift_native_start_input(struct rift_output *);
void rift_native_finish(struct rift_output *);
bool rift_native_owns_vt(void);
bool rift_native_active(const struct rift_output *);
bool rift_native_switch_vt(const struct rift_output *, unsigned);
#ifdef __cplusplus
}
#endif
