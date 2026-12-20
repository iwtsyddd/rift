// The output/scene headers use C99 array parameters that aren't valid C++.
#pragma once
#include <stdbool.h>
#include <wayland-server-core.h>
#ifdef __cplusplus
extern "C" {
#endif
struct wlr_xdg_surface;
struct rift_output {
    struct wlr_backend *backend;
    struct wlr_renderer *renderer;
    struct wlr_allocator *allocator;
    struct wlr_scene *scene;
    struct wlr_output *output;
    struct wlr_scene_output *viewport;
    struct wl_signal *input, *frame, *request_state, *destroy, *backend_destroy;
};
bool rift_output_init(struct rift_output *, struct wl_display *);
bool rift_output_start(struct rift_output *, struct wl_display *);
bool rift_output_resize(struct rift_output *, void *event);
void rift_output_size(struct rift_output *, int *w, int *h);
bool rift_output_attach(struct rift_output *, struct wlr_xdg_surface *);
bool rift_output_frame(struct rift_output *);
void rift_output_finish(struct rift_output *);
#ifdef __cplusplus
}
#endif
