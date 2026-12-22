#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <pixman.h>
struct wlr_render_pass;
struct rift_output;
struct wl_display;
struct wlr_seat;
struct wlr_output_state;
#ifdef __cplusplus
extern "C" {
#endif
void rift_shot_request(struct rift_output *, struct wl_display *, struct wlr_seat *);
void rift_shot_begin_region(struct rift_output *, struct wl_display *, struct wlr_seat *, uint32_t accent);
bool rift_shot_selecting(const struct rift_output *);
void rift_shot_button(struct rift_output *, double x, double y, bool down);
void rift_shot_motion(struct rift_output *, double x, double y);
struct wlr_buffer *rift_shot_snapshot(struct rift_output *,int width,int height);
bool rift_shot_paint(struct rift_output *, struct wlr_render_pass *, pixman_region32_t *damage);
bool rift_shot_hide_cursor(const struct rift_output *);
void rift_shot_frame(struct rift_output *, const struct wlr_output_state *);
void rift_shot_cancel_pending(struct rift_output *);
void rift_shot_finish(struct rift_output *);
#ifdef __cplusplus
}
#endif
