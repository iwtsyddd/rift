#include "output.h"
#include <time.h>
#include <stdlib.h>
#include <wlr/types/wlr_cursor.h>
#include <wlr/types/wlr_xcursor_manager.h>
#include <wlr/types/wlr_output_layout.h>
#include <wlr/types/wlr_subcompositor.h>
#include <wlr/backend/wayland.h>
#include <wlr/render/allocator.h>
#include <wlr/render/pixman.h>
#include <wlr/types/wlr_scene.h>
#include <wlr/types/wlr_xdg_shell.h>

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
    g->layout = wlr_output_layout_create(d);
    if (!g->layout || !wlr_output_layout_add(g->layout, g->output, 0, 0)) return false;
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
bool rift_window_create(struct rift_output *g, struct wlr_xdg_surface *xdg, struct rift_window_scene *win) {
    win->root = wlr_scene_tree_create(&g->scene->tree);
    if (!win->root) return false;
    wlr_scene_node_set_enabled(&win->root->node, false);
    win->content = wlr_scene_subsurface_tree_create(win->root, xdg->surface);
    return win->content != NULL;
}
void rift_window_place(struct rift_window_scene *win, struct wlr_xdg_surface *xdg,
        bool visible, int x, int y, int width, int height) {
    if (visible) {
        struct wlr_box clip = { xdg->geometry.x, xdg->geometry.y, width, height };
        wlr_scene_node_set_position(&win->root->node, x, y);
        wlr_scene_node_set_position(&win->content->node, -clip.x, -clip.y);
        // Only crop this toplevel's content, not its popup subtree.
        wlr_scene_subsurface_tree_set_clip(&win->content->node, &clip);
    }
    wlr_scene_node_set_enabled(&win->root->node, visible);
}
void rift_window_destroy(struct rift_window_scene *win) {
    if (win->root) wlr_scene_node_destroy(&win->root->node);
}
struct wlr_scene_tree *rift_popup_create(struct wlr_scene_tree *parent, struct wlr_xdg_surface *xdg) {
    return wlr_scene_xdg_surface_create(parent, xdg);
}
struct wl_signal *rift_tree_destroy_signal(struct wlr_scene_tree *tree) {
    return &tree->node.events.destroy;
}
struct rift_cursor_image {
    struct wlr_cursor *cursor;
    struct wlr_xcursor_manager *theme;
};
struct rift_cursor_image *rift_cursor_create(struct rift_output *g) {
    struct rift_cursor_image *image = calloc(1, sizeof(*image));
    if (!image) return NULL;
    image->cursor = wlr_cursor_create();
    image->theme = wlr_xcursor_manager_create(NULL, 24);
    if (!image->cursor || !image->theme || !wlr_xcursor_manager_load(image->theme, 1)) {
        rift_cursor_destroy(image); return NULL;
    }
    wlr_cursor_attach_output_layout(image->cursor, g->layout);
    rift_cursor_shape(image, "default");
    return image;
}
void rift_cursor_move(struct rift_cursor_image *i, double x, double y) {
    wlr_cursor_warp_closest(i->cursor, NULL, x, y);
}
void rift_cursor_shape(struct rift_cursor_image *i, const char *name) {
    wlr_cursor_set_xcursor(i->cursor, i->theme,
        wlr_xcursor_manager_get_xcursor(i->theme, name, 1) ? name : "left_ptr");
}
void rift_cursor_surface(struct rift_cursor_image *i, struct wlr_surface *s, int x, int y) {
    wlr_cursor_set_surface(i->cursor, s, x, y);
}
void rift_cursor_destroy(struct rift_cursor_image *i) {
    if (!i) return;
    if (i->cursor) wlr_cursor_destroy(i->cursor);
    if (i->theme) wlr_xcursor_manager_destroy(i->theme);
    free(i);
}
struct wl_surface *rift_parent_surface(struct rift_output *g) {
    return wlr_wl_output_get_surface(g->output);
}
struct wlr_surface *rift_surface_at(struct rift_output *g, double x, double y) {
    double sx, sy;
    struct wlr_scene_node *node = wlr_scene_node_at(&g->scene->tree.node, x, y, &sx, &sy);
    if (!node || node->type != WLR_SCENE_NODE_BUFFER) return NULL;
    struct wlr_scene_surface *ss = wlr_scene_surface_try_from_buffer(wlr_scene_buffer_from_node(node));
    return ss ? ss->surface : NULL;
}
bool rift_surface_origin(struct wlr_surface *s, double *x, double *y) {
    *x = *y = 0;
    while (s && s->mapped) {
        struct wlr_subsurface *sub = wlr_subsurface_try_from_wlr_surface(s);
        if (!sub) break;
        *x += sub->current.x;
        *y += sub->current.y;
        s = sub->parent;
    }
    if (!s || !s->mapped) return false;
    struct wlr_xdg_surface *xdg = wlr_xdg_surface_try_from_wlr_surface(s);
    struct wlr_scene_tree *tree = xdg ? xdg->data : NULL;
    int lx, ly;
    if (!tree || !wlr_scene_node_coords(&tree->node, &lx, &ly)) return false;
    *x += (double)lx - xdg->geometry.x;
    *y += (double)ly - xdg->geometry.y;
    return true;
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
    if (g->layout) wlr_output_layout_destroy(g->layout);
    if (g->backend) wlr_backend_destroy(g->backend);
    if (g->allocator) wlr_allocator_destroy(g->allocator);
    if (g->renderer) wlr_renderer_destroy(g->renderer);
}
