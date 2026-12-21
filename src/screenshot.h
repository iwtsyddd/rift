#pragma once
struct rift_output;
struct wl_display;
struct wlr_seat;
struct wlr_output_state;
#ifdef __cplusplus
extern "C" {
#endif
void rift_shot_request(struct rift_output *, struct wl_display *, struct wlr_seat *);
void rift_shot_frame(struct rift_output *, const struct wlr_output_state *);
void rift_shot_cancel_pending(struct rift_output *);
void rift_shot_finish(struct rift_output *);
#ifdef __cplusplus
}
#endif
