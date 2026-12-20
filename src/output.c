#include "output.h"
#include <time.h>
#include <wlr/backend/wayland.h>
#include <wlr/render/allocator.h>
#include <wlr/render/pixman.h>
#include <wlr/types/wlr_scene.h>

bool rift_output_init(struct rift_output *g, struct wl_display *d) {
    // Explicit Wayland parent. There is deliberately no auto/DRM backend.
    g->backend = wlr_wl_backend_create(wl_display_get_event_loop(d), NULL);
    if (!g->backend) return false;
    g->input = &g->backend->events.new_input;
    g->backend_destroy = &g->backend->events.destroy;
    g->renderer = wlr_pixman_renderer_create();
    if (!g->renderer || !wlr_renderer_init_wl_shm(g->renderer, d)) return false;
    g->allocator = wlr_allocator_autocreate(g->backend, g->renderer);
    g->scene = wlr_scene_create();
    return g->allocator && g->scene;
}

bool rift_output_start(struct rift_output *g, struct wl_display *d) {
    if (!wlr_backend_start(g->backend)) return false;
    g->output = wlr_wl_output_create(g->backend);
    if (!g->output || !wlr_output_init_render(g->output, g->allocator, g->renderer)) return false;
    wlr_wl_output_set_title(g->output, "Rift");
    wlr_wl_output_set_app_id(g->output, "org.rift.Nested");
    struct wlr_output_state state;
    wlr_output_state_init(&state);
    wlr_output_state_set_enabled(&state, true);
    wlr_output_state_set_scale(&state, 1.0f);
    bool ok = wlr_output_commit_state(g->output, &state);
    wlr_output_state_finish(&state);
    if (!ok) return false;
    wlr_output_create_global(g->output, d);
    g->viewport = wlr_scene_output_create(g->scene, g->output);
    g->frame = &g->output->events.frame;
    g->request_state = &g->output->events.request_state;
    g->destroy = &g->output->events.destroy;
    wlr_output_schedule_frame(g->output);
    return g->viewport != NULL;
}

bool rift_output_resize(struct rift_output *g, void *event) {
    const struct wlr_output_event_request_state *req = event;
    return wlr_output_commit_state(g->output, req->state);
}
void rift_output_size(struct rift_output *g, int *w, int *h) {
    wlr_output_effective_resolution(g->output, w, h);
}
bool rift_output_attach(struct rift_output *g, struct wlr_xdg_surface *surface) {
    // wlroots removes this subtree when the xdg surface is destroyed.
    return wlr_scene_xdg_surface_create(&g->scene->tree, surface) != NULL;
}
bool rift_output_frame(struct rift_output *g) {
    if (!wlr_scene_output_commit(g->viewport, NULL)) return false;
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    wlr_scene_output_send_frame_done(g->viewport, &now);
    return true;
}
void rift_output_finish(struct rift_output *g) {
    if (g->scene) wlr_scene_node_destroy(&g->scene->tree.node);
    if (g->backend) wlr_backend_destroy(g->backend);
    if (g->allocator) wlr_allocator_destroy(g->allocator);
    if (g->renderer) wlr_renderer_destroy(g->renderer);
}
