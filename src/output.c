#include "output.h"
#include <time.h>
#include <drm_fourcc.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <wlr/render/pass.h>
#include <wlr/render/wlr_texture.h>
#include <wlr/util/transform.h>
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
    // The scene's rectangular opaque-region optimization cannot know our
    // rounded coverage. Do not lose damage from a popup behind a cut corner.
    // 0.20.2 reads this option at creation; do not export it to child apps.
    const char *old = getenv("WLR_SCENE_DISABLE_VISIBILITY");
    char *saved = old ? strdup(old) : NULL;
    if ((old && !saved) || setenv("WLR_SCENE_DISABLE_VISIBILITY", "1", 1) != 0) {
        free(saved);
        return false;
    }
    g->scene = wlr_scene_create();
    if (saved) setenv("WLR_SCENE_DISABLE_VISIBILITY", saved, 1);
    else unsetenv("WLR_SCENE_DISABLE_VISIBILITY");
    free(saved);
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
    win->output = g;
    pixman_region32_init(&win->shape);
    win->root = wlr_scene_tree_create(&g->scene->tree);
    if (!win->root) return false;
    win->root->node.data = win;
    wlr_scene_node_set_enabled(&win->root->node, false);
    win->content = wlr_scene_subsurface_tree_create(win->root, xdg->surface);
    return win->content != NULL;
}
// Binary circular clip at pixel centers. Only the corner bands need rows;
// Pixman coalesces identical spans. No masks are painted over the scene.
static void update_shape(struct rift_window_scene *win, int x, int y, int w, int h) {
    if (x == win->x && y == win->y && w == win->width && h == win->height) return;
    struct wlr_damage_ring *ring = &win->output->viewport->damage_ring;
    // The mask can change even if the client keeps its old SHM buffer.
    wlr_damage_ring_add(ring, &win->shape);
    win->x = x; win->y = y; win->width = w; win->height = h;
    int r = 16;
    if (w / 2 < r) r = w / 2;
    if (h / 2 < r) r = h / 2;
    pixman_region32_t *shape = &win->shape;
    pixman_region32_clear(shape);
    pixman_region32_union_rect(shape, shape, x, y + r, w, h - 2*r);
    for (int i = 0; i < r; ++i) {
        int dy = 2*(r-i)-1, inset = 0;
        while (inset < r) {
            int dx = 2*(r-inset)-1;
            if (dx*dx + dy*dy <= 4*r*r) break;
            ++inset;
        }
        pixman_region32_union_rect(shape, shape, x + inset, y + i, w - 2*inset, 1);
        pixman_region32_union_rect(shape, shape, x + inset, y + h-1-i, w - 2*inset, 1);
    }
    wlr_damage_ring_add(ring, shape);
    wlr_output_schedule_frame(win->output->output);
}
void rift_window_place(struct rift_window_scene *win, struct wlr_xdg_surface *xdg,
        bool visible, int x, int y, int width, int height) {
    if (visible) {
        update_shape(win, x, y, width, height);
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
    pixman_region32_fini(&win->shape);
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
    if (g->overlay) return NULL; // The keyboard launcher is modal.
    if (g->panel && x >= 0 && x < g->panel_w && y >= g->panel_y && y < g->panel_y + g->panel_h)
        return NULL; // The strip has no input targets and covers any protruding popup.
    // Root children are windows. Test their popup trees normally, including
    // outside their owner. Skip only rounded-away *content* and keep walking.
    struct wlr_scene_node *root, *part;
    wl_list_for_each_reverse(root, &g->scene->tree.children, link) {
        struct rift_window_scene *win = root->data;
        if (!root->enabled || !win) continue;
        wl_list_for_each_reverse(part, &win->root->children, link) {
            if (part == &win->content->node &&
                    !pixman_region32_contains_point(&win->shape, floor(x), floor(y), NULL)) continue;
            struct wlr_scene_node *hit = wlr_scene_node_at(part, x, y, NULL, NULL);
            if (!hit || hit->type != WLR_SCENE_NODE_BUFFER) continue;
            struct wlr_scene_surface *ss = wlr_scene_surface_try_from_buffer(wlr_scene_buffer_from_node(hit));
            if (ss) return ss->surface;
        }
    }
    return NULL;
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
struct paint {
    struct wlr_render_pass *pass;
    const pixman_region32_t *damage;
    struct wlr_scene_tree *root;
};
static void paint_surface(struct wlr_scene_buffer *buf, int x, int y, void *data) {
    struct paint *p = data;
    struct wlr_scene_surface *ss = wlr_scene_surface_try_from_buffer(buf);
    if (!ss || !buf->buffer) return;
    struct wlr_texture *tex = wlr_surface_get_texture(ss->surface);
    if (!tex) return;
    pixman_region32_t clip;
    pixman_region32_init(&clip);
    pixman_region32_copy(&clip, p->damage);
    for (struct wlr_scene_node *n = &buf->node; n->parent; n = &n->parent->node) {
        if (n->parent->node.parent != p->root) continue;
        struct rift_window_scene *win = n->parent->node.data;
        if (win && n == &win->content->node) {
            pixman_region32_intersect(&clip, &clip, &win->shape);
            break;
        }
    }
    if (pixman_region32_not_empty(&clip)) {
        wlr_render_pass_add_texture(p->pass, &(struct wlr_render_texture_options){
            .texture = tex, .src_box = buf->src_box,
            .dst_box = {x, y, buf->dst_width, buf->dst_height}, .clip = &clip,
            .alpha = &buf->opacity, .filter_mode = buf->filter_mode,
            .transform = wlr_output_transform_invert(buf->transform),
        });
    }
    pixman_region32_fini(&clip);
}
// Build before swapping: a failed upload leaves the previous strip intact.
static bool replace_strip(struct rift_output *g, struct wlr_texture **tex,
        const uint32_t *argb, struct wlr_box old, struct wlr_box next_box) {
    struct wlr_texture *next = argb ? wlr_texture_from_pixels(g->renderer,
        DRM_FORMAT_ARGB8888, next_box.width * 4, next_box.width, next_box.height, argb) : NULL;
    if (argb && !next) return false;
    struct wlr_damage_ring *ring = &g->viewport->damage_ring;
    if (*tex) {
        wlr_damage_ring_add_box(ring, &old);
        wlr_texture_destroy(*tex);
    }
    *tex = next;
    if (next) wlr_damage_ring_add_box(ring, &next_box);
    wlr_output_schedule_frame(g->output);
    return true;
}
bool rift_output_panel(struct rift_output *g, const uint32_t *argb, int w, int h, int y) {
    if (!replace_strip(g, &g->panel, argb, (struct wlr_box){0,g->panel_y,g->panel_w,g->panel_h},
            (struct wlr_box){0,y,w,h})) return false;
    g->panel_y = y; g->panel_w = w; g->panel_h = h;
    return true;
}
bool rift_output_overlay(struct rift_output *g, const uint32_t *argb, int w, int h, int x, int y) {
    if (!replace_strip(g, &g->overlay, argb, (struct wlr_box){g->overlay_x,g->overlay_y,g->overlay_w,g->overlay_h},
            (struct wlr_box){x,y,w,h})) return false;
    g->overlay_x = x; g->overlay_y = y; g->overlay_w = w; g->overlay_h = h;
    return true;
}
static bool paint_output(struct rift_output *g) {
    // This backend owns one untransformed scale-1 Wayland output. Keep the
    // scene's cropped surface geometry, stacking, damage ring and callbacks.
    struct wlr_damage_ring *ring = &g->viewport->damage_ring;
    if (!g->output->needs_frame && !pixman_region32_not_empty(&ring->current)) return true;
    struct wlr_output_state state;
    wlr_output_state_init(&state);
    struct wlr_render_pass *pass = wlr_output_begin_render_pass(g->output, &state, NULL);
    bool ok = false;
    if (pass) {
        pixman_region32_t damage;
        pixman_region32_init(&damage);
        wlr_output_state_set_damage(&state, &ring->current);
        wlr_damage_ring_rotate_buffer(ring, state.buffer, &damage);
        wlr_render_pass_add_rect(pass, &(struct wlr_render_rect_options){
            .box = {0, 0, g->output->width, g->output->height},
            .color = {0, 0, 0, 1}, .clip = &damage,
            .blend_mode = WLR_RENDER_BLEND_MODE_NONE,
        });
        struct paint p = {pass, &damage, &g->scene->tree};
        wlr_scene_node_for_each_buffer(&g->scene->tree.node, paint_surface, &p);
        if (g->panel) wlr_render_pass_add_texture(pass, &(struct wlr_render_texture_options){
            .texture = g->panel, .dst_box = {0, g->panel_y, g->panel_w, g->panel_h}, .clip = &damage,
        });
        if (g->overlay) wlr_render_pass_add_texture(pass, &(struct wlr_render_texture_options){
            .texture = g->overlay, .dst_box = {g->overlay_x,g->overlay_y,g->overlay_w,g->overlay_h}, .clip = &damage,
        });
        wlr_output_add_software_cursors_to_render_pass(g->output, pass, &damage);
        ok = wlr_render_pass_submit(pass) && wlr_output_commit_state(g->output, &state);
        pixman_region32_fini(&damage);
    }
    wlr_output_state_finish(&state);
    return ok;
}
bool rift_output_frame(struct rift_output *g) {
    if (!paint_output(g)) return false;
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    wlr_scene_output_send_frame_done(g->viewport, &now);
    return true;
}
void rift_output_finish(struct rift_output *g) {
    if (g->panel) wlr_texture_destroy(g->panel);
    if (g->overlay) wlr_texture_destroy(g->overlay);
    if (g->scene) wlr_scene_node_destroy(&g->scene->tree.node);
    if (g->layout) wlr_output_layout_destroy(g->layout);
    if (g->backend) wlr_backend_destroy(g->backend);
    if (g->allocator) wlr_allocator_destroy(g->allocator);
    if (g->renderer) wlr_renderer_destroy(g->renderer);
}
