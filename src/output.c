#include "output.h"
#include "screenshot.h"
#include "scroll_stats.h"
#include "native_backend.h"
#include "ghost.h"
#include <wlr/types/wlr_buffer.h>
#include "effect.h"
#include <time.h>
#include <drm_fourcc.h>
#include <cairo.h>
#include <wlr/interfaces/wlr_buffer.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <wlr/render/pass.h>
#include <wlr/render/wlr_texture.h>
#include <wlr/util/transform.h>
#include <wlr/util/edges.h>
#include <wlr/types/wlr_cursor.h>
#include <wlr/types/wlr_xcursor_manager.h>
#include <wlr/types/wlr_output_layout.h>
#include <wlr/types/wlr_subcompositor.h>
#include <wlr/backend/wayland.h>
#include <wlr/config.h>
#include <wlr/render/allocator.h>
#include <wlr/render/swapchain.h>
#include <wlr/render/pixman.h>
#if WLR_HAS_VULKAN_RENDERER
#include <wlr/render/vulkan.h>
#endif
#include <wlr/types/wlr_scene.h>
#include <wlr/types/wlr_presentation_time.h>
#include <wlr/types/wlr_xdg_shell.h>
#include "presented.h"

static bool init_renderer(struct rift_output *g, struct wl_display *d, const char *name) {
    if (!name || !*name || strcmp(name, "pixman") == 0) {
        g->renderer = wlr_pixman_renderer_create();
        if (!g->renderer || !wlr_renderer_init_wl_shm(g->renderer, d)) return false;
    } else if (strcmp(name, "vulkan") == 0) {
#if WLR_HAS_VULKAN_RENDERER
        // Use the output backend's DRM device for buffer sharing.
        const int fd = wlr_backend_get_drm_fd(g->backend);
        if (fd < 0) {
            fputs("rift: Vulkan requires an accessible DRM device and DMA-BUF support\n", stderr);
            return false;
        }
        g->renderer = wlr_vk_renderer_create_with_drm_fd(fd);
        if (!g->renderer || !wlr_renderer_init_wl_display(g->renderer, d)) {
            fputs("rift: could not initialize the Vulkan renderer or its buffer protocols\n", stderr);
            return false;
        }
#else
        fputs("rift: wlroots was built without Vulkan support\n", stderr);
        return false;
#endif
    } else {
        fprintf(stderr, "rift: unknown RIFT_RENDERER '%s' (expected pixman or vulkan)\n", name);
        return false;
    }
    g->allocator = wlr_allocator_autocreate(g->backend, g->renderer);
    if (!g->allocator && name && strcmp(name, "vulkan") == 0)
        fputs("rift: could not create a Vulkan DMA-BUF allocator for this output\n", stderr);
    return g->allocator != NULL;
}

bool rift_output_init(struct rift_output *g, struct wl_display *d, const char *renderer, bool native) {
    g->native = native;
    if (native) {
        if (!rift_native_backends(g, wl_display_get_event_loop(d))) return false;
    } else {
        g->backend = wlr_wl_backend_create(wl_display_get_event_loop(d), NULL);
    }
    if (!g->backend) return false;
    g->backend_destroy = &g->backend->events.destroy;
    g->output_added = &g->backend->events.new_output;
    if (!init_renderer(g, d, renderer)) return false;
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
    return g->scene && wlr_presentation_create(d, g->backend, 2);
}

// The DRM backend reports existing connectors during start. Use the first
// connector whose preferred mode commits; leave other displays untouched.
struct initial_output { struct wl_listener added; struct rift_output *g; };
static bool enable_output(struct rift_output *g, struct wlr_output *out) {
    if (!out || !wlr_output_init_render(out, g->allocator, g->renderer)) return false;
    if (!g->native) {
        wlr_wl_output_set_title(out, "Rift");
        wlr_wl_output_set_app_id(out, "org.rift.Nested");
    }
    struct wlr_output_state state;
    wlr_output_state_init(&state);
    wlr_output_state_set_enabled(&state, true);
    wlr_output_state_set_scale(&state, 1.0f);
    bool ok = (!g->native || rift_native_set_mode(out, &state)) && wlr_output_commit_state(out, &state);
    wlr_output_state_finish(&state);
    if (ok) g->output = out;
    return ok;
}
static void initial_connector(struct wl_listener *listener, void *data) {
    struct initial_output *pick = wl_container_of(listener, pick, added);
    if (!pick->g->output) enable_output(pick->g, data);
}
static bool bind_output(struct rift_output *g, struct wl_display *d) {
    if (!wlr_output_layout_add(g->layout, g->output, 0, 0)) return false;
    g->viewport = wlr_scene_output_create(g->scene, g->output);
    g->frame = &g->output->events.frame;
    g->request_state = &g->output->events.request_state;
    g->destroy = &g->output->events.destroy;
    if (!g->viewport) {
        wlr_output_layout_remove(g->layout,g->output);
        return false;
    }
    wlr_output_schedule_frame(g->output);
    g->scroll_stats=rift_scroll_stats_create(g->output,wl_display_get_event_loop(d));
#if WLR_HAS_VULKAN_RENDERER
    if (wlr_renderer_is_vk(g->renderer)) fputs("rift: Vulkan renderer active\n", stderr);
#endif
    return true;
}

bool rift_output_start(struct rift_output *g, struct wl_display *d) {
    g->layout=wlr_output_layout_create(d);
    if (!g->layout) return false;
    if (g->native) {
        struct initial_output pick = {.added.notify = initial_connector, .g = g};
        wl_signal_add(&g->backend->events.new_output, &pick.added);
        bool started = wlr_backend_start(g->backend);
        wl_list_remove(&pick.added.link);
        if (!started || !g->output) {
            fputs("rift: no connected DRM output with a usable mode on this GPU\n", stderr);
            return false;
        }
    } else if (!wlr_backend_start(g->backend) || !enable_output(g, wlr_wl_output_create(g->backend))) {
        return false;
    }
    return bind_output(g,d);
}
bool rift_output_rebind(struct rift_output *g,struct wl_display *d,struct wlr_output *output) {
    if (g->output || !g->native || !rift_native_active(g) || !rift_native_owns_vt()) return false;
    if (!enable_output(g,output)) return false;
    if (bind_output(g,d)) return true;
    g->output=NULL;
    g->viewport=NULL;
    g->frame=g->request_state=g->destroy=NULL;
    return false;
}
struct wl_signal *rift_output_destroy_signal(struct wlr_output *output) {
    return &output->events.destroy;
}
void rift_output_detach(struct rift_output *g) {
    // wlroots already owns destruction of the scene output, layout entry
    // and client wl_output global. Never dereference their stale pointers.
    g->output=NULL;
    g->viewport=NULL;
    g->frame=g->request_state=g->destroy=NULL;
    rift_shot_finish(g);
    rift_scroll_stats_destroy(g->scroll_stats);
    g->scroll_stats=NULL;
    if (g->overlay) wlr_texture_destroy(g->overlay);
    g->overlay=NULL;
    feedback_strip_free(&g->overlay_opaque);
    if(g->toast) wlr_texture_destroy(g->toast);
    g->toast=NULL;g->toast_count=0;
    feedback_strip_free(&g->toast_opaque);
    g->overlay_x=g->overlay_y=g->overlay_w=g->overlay_h=0;
    g->transformed_popup=false;
    g->present_rejected=false;
}
bool rift_output_resize(struct rift_output *g, void *event) {
    const struct wlr_output_event_request_state *req = event;
    const int width = g->output->width, height = g->output->height;
    if (!wlr_output_commit_state(g->output, req->state)) return false;
    if (g->output->width != width || g->output->height != height) {
        wlr_damage_ring_add_whole(&g->viewport->damage_ring);
        rift_schedule_frame(g);
    }
    return true;
}
void rift_output_size(struct rift_output *g, int *w, int *h) {
    if (g->output) wlr_output_effective_resolution(g->output, w, h);
    else *w=*h=0;
}
bool rift_window_create(struct rift_output *g, struct wlr_xdg_surface *xdg, struct rift_window_scene *win) {
    win->output = g;
    win->main_surface = xdg->surface;
    pixman_region32_init(&win->shape);
    rift_outline_init(&win->outline);
    win->opacity = 1.f;
    win->effect_frame = RIFT_EFFECT_FRAMES - 1;
    win->root = wlr_scene_tree_create(&g->scene->tree);
    if (!win->root) return false;
    win->root->node.data = win;
    wlr_scene_node_set_enabled(&win->root->node, false);
    win->content = wlr_scene_subsurface_tree_create(win->root, xdg->surface);
    return win->content != NULL;
}
// Binary circular clip at pixel centers. Only the corner bands need rows;
// Pixman coalesces identical spans. No masks are painted over the scene.
static void rounded(pixman_region32_t *shape, int x, int y, int w, int h, int r) {
    pixman_region32_clear(shape);
    if (w <= 0 || h <= 0) return;
    if (w / 2 < r) r = w / 2;
    if (h / 2 < r) r = h / 2;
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
}
#include "ghost_impl.h"

static void update_outline(struct rift_window_scene *win) {
    win->outline_valid = rift_outline_build(&win->outline, win->x, win->y, win->width,
        win->height, win->edge_to_edge ? 0 : RIFT_CORNER_RADIUS, win->border_width);
}
static bool transformed(const struct rift_window_scene *win) {
    return win->content_scale != 1.0 ||
        win->x != win->root->node.x || win->y != win->root->node.y;
}
static void damage_window(const struct rift_window_scene *win) {
    if (!win->output->output || win->width <= 0 || win->height <= 0) return;
    wlr_damage_ring_add_box(&win->output->viewport->damage_ring,
        &(struct wlr_box){win->x, win->y, win->width, win->height});
}
static void invalidate(struct rift_window_scene *win) {
    if (!win->output->output) return;
    damage_window(win);
    wlr_output_schedule_frame(win->output->output);
}
static void damage_ring(struct rift_window_scene *win) {
    if (!win->output->output) return;
    if (!win->outline_valid) { invalidate(win); return; }
    struct wlr_damage_ring *ring = &win->output->viewport->damage_ring;
    bool changed = false;
    for (unsigned i = 1; i <= RIFT_COVERAGE_STEPS; ++i)
        if (pixman_region32_not_empty(&win->outline.ring[i])) {
            wlr_damage_ring_add(ring, &win->outline.ring[i]);
            changed = true;
        }
    if (changed) wlr_output_schedule_frame(win->output->output);
}
// Scene order is also the painter's order and the reverse input order.
void rift_window_stack(struct rift_window_scene *win, bool floating) {
    win->floating = floating;
    struct wlr_scene_node *node = &win->root->node;
    if (floating) { wlr_scene_node_raise_to_top(node); return; }
    struct wlr_scene_node *p;
    wl_list_for_each(p, &node->parent->children, link) {
        struct rift_window_scene *other = p->data;
        if (other && other->floating) { wlr_scene_node_place_below(node, p); break; }
    }
}
void rift_window_style(struct rift_window_scene *win, bool edge_to_edge, int width, uint32_t color) {
    if (edge_to_edge) width = 0;
    const bool shape_changed = win->edge_to_edge != edge_to_edge;
    if (shape_changed || width != win->border_width) {
        win->edge_to_edge = edge_to_edge;
        win->border_width = width;
        win->border_color = color;
        if (shape_changed)
            rounded(&win->shape, win->x, win->y, win->width, win->height,
                edge_to_edge ? 0 : RIFT_CORNER_RADIUS);
        update_outline(win);
        invalidate(win);
    } else if (color != win->border_color) {
        win->border_color = color;
        damage_ring(win);
    }
}
void rift_window_effect_phase(struct rift_window_scene *win, float phase) {
    if (!isfinite(phase)) phase = 1.f;
    unsigned frame = lroundf(fminf(fmaxf(phase, 0.f), 1.f) * (RIFT_EFFECT_FRAMES - 1));
    if (win->effect_frame == frame) return;
    win->effect_frame = frame;
    // Invoked before painting; no additional frame is needed for this damage.
    if (win->output->effect_animated && !win->edge_to_edge && win->root->node.enabled &&
        win->output->output)
        damage_window(win);
}
void rift_window_opacity(struct rift_window_scene *win, float opacity) {
    if (opacity == win->opacity) return;
    win->opacity = opacity;
    // Called at the start of an output frame; don't request an extra one here.
    if (win->root->node.enabled && win->output->output)
        damage_window(win);
}
void rift_schedule_frame(struct rift_output *g) {
    if (!g->output || !rift_native_active(g)) return;
    if (g->scroll_stats) rift_trace(g->scroll_stats,RIFT_T_REQUEST,g->output->commit_seq,0,0,0);
    wlr_output_schedule_frame(g->output);
}
void rift_damage_all(struct rift_output *g) {
    if (!g->viewport || !g->output) return;
    wlr_damage_ring_add_whole(&g->viewport->damage_ring);
    rift_schedule_frame(g);
}
static void update_shape(struct rift_window_scene *win, int x, int y, int w, int h) {
    if (x == win->x && y == win->y && w == win->width && h == win->height) return;
    invalidate(win);
    const int dx=x-win->x, dy=y-win->y;
    win->x=x; win->y=y;
    if (w==win->width && h==win->height) {
        // A live drag translates identical coverage; no rasterization,
        // new texture, or resize of client buffers on each pointer event.
        pixman_region32_translate(&win->shape,dx,dy);
        if (win->outline_valid) {
            struct rift_outline *a=&win->outline;
            pixman_region32_translate(&a->core,dx,dy);
            for(unsigned k=1;k<=RIFT_COVERAGE_STEPS;++k) pixman_region32_translate(&a->ring[k],dx,dy);
            for(size_t k=0;k<a->count;++k) pixman_region32_translate(&a->fringe[k].clip,dx,dy);
        }
    } else {
        win->width=w; win->height=h;
        rounded(&win->shape,x,y,w,h,win->edge_to_edge ? 0 : RIFT_CORNER_RADIUS);
        update_outline(win);
    }
    invalidate(win);
}
void rift_window_place(struct rift_window_scene *win, struct wlr_xdg_surface *xdg,
        bool visible, int scene_x, int scene_y, int clip_width, int clip_height,
        int x, int y, int width, int height, double scale) {
    bool was_transformed = win->root->node.enabled && transformed(win);
    if (visible) {
        update_shape(win, x, y, width, height);
        win->content_scale = scale;
        struct wlr_box clip = { xdg->geometry.x, xdg->geometry.y, clip_width, clip_height };
        wlr_scene_node_set_position(&win->root->node, scene_x, scene_y);
        wlr_scene_node_set_position(&win->content->node, -clip.x, -clip.y);
        // Only crop this toplevel's content, not its popup subtree.
        wlr_scene_subsurface_tree_set_clip(&win->content->node, &clip);
    }
    if (visible != win->root->node.enabled) invalidate(win);
    wlr_scene_node_set_enabled(&win->root->node, visible);
    if (win->output->output && was_transformed && (!visible || !transformed(win))) {
        // Repaint the last pose even if a rounded position didn't change.
        // paint_output separately handles unbounded transformed popups.
        invalidate(win);
    }
}
void rift_drag_source(struct rift_output *g, struct rift_window_scene *win) {
    if (g->drag_source == win) return;
    if (g->drag_source) invalidate(g->drag_source);
    g->drag_source=win;
    if (win) invalidate(win);
}
static unsigned drop_edges(struct wlr_box b,int inset,int line,struct wlr_box edges[4]) {
    b.x+=inset; b.y+=inset; b.width-=2*inset; b.height-=2*inset;
    if (b.width<2*line || b.height<2*line) return 0;
    edges[0]=(struct wlr_box){b.x,b.y,b.width,line};
    edges[1]=(struct wlr_box){b.x,b.y+b.height-line,b.width,line};
    edges[2]=(struct wlr_box){b.x,b.y+line,line,b.height-line*2};
    edges[3]=(struct wlr_box){b.x+b.width-line,b.y+line,line,b.height-line*2};
    return 4;
}
static struct wlr_box drop_box(const struct rift_output *g) {
    return (struct wlr_box){g->drop_x,g->drop_y,g->drop_w,g->drop_h};
}
void rift_drop_outline(struct rift_output *g,int x,int y,int w,int h,uint32_t color) {
    if (x==g->drop_x && y==g->drop_y && w==g->drop_w && h==g->drop_h && color==g->drop_color) return;
    const struct wlr_box boxes[2]={drop_box(g),{x,y,w,h}};
    g->drop_x=x; g->drop_y=y; g->drop_w=w; g->drop_h=h; g->drop_color=color;
    if (!g->output) return;
    bool changed=false;
    for (unsigned j=0;j<2;++j) {
        struct wlr_box edges[4];
        unsigned count=drop_edges(boxes[j],6,5,edges);
        for(unsigned i=0;i<count;++i) {
            wlr_damage_ring_add_box(&g->viewport->damage_ring,&edges[i]);
            changed=true;
        }
    }
    if (changed) rift_schedule_frame(g);
}
void rift_window_destroy(struct rift_window_scene *win) {
    rift_ghost_enable(win,false);
    if (win->output->drag_source==win) rift_drag_source(win->output,NULL);
    if (win->root) wlr_scene_node_destroy(&win->root->node);
    pixman_region32_fini(&win->shape);
    rift_outline_fini(&win->outline);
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
    return g->native ? NULL : wlr_wl_output_get_surface(g->output);
}
static void scene_coords(const struct rift_window_scene *win, double *x, double *y) {
    *x = (*x - win->x) / win->content_scale + win->root->node.x;
    *y = (*y - win->y) / win->content_scale + win->root->node.y;
}
static unsigned float_edges(const struct rift_window_scene *win, double x, double y) {
    if (!win->width || !win->height) return 0;
    const int w = win->width/4 < 5 ? win->width/4 : 5;
    const int h = win->height/4 < 5 ? win->height/4 : 5;
    const double u=x-win->x, v=y-win->y;
    if (u < -w || v < -h || u >= win->width+w || v >= win->height+h) return 0;
    unsigned edges=0;
    if (w && u < w) edges |= WLR_EDGE_LEFT;
    else if (w && u >= win->width-w) edges |= WLR_EDGE_RIGHT;
    if (h && v < h) edges |= WLR_EDGE_TOP;
    else if (h && v >= win->height-h) edges |= WLR_EDGE_BOTTOM;
    return edges;
}

static struct wlr_surface *scene_hit(struct rift_output *g, double x, double y,
        struct rift_window_scene **frame, unsigned *edges) {
    if (rift_toast_at(g,x,y)>=0) return NULL;
    if (g->overlay) return NULL; // Eidos overlays are modal; no hit-through into clients.
    if (g->panel && x >= 0 && x < g->panel_w && y >= g->panel_y && y < g->panel_y + g->panel_h)
        return NULL; // The strip belongs to Eidos, never a protruding client popup.
    // Root children are windows. Test their popup trees normally, including
    // outside their owner. Skip only rounded-away *content* and keep walking.
    struct wlr_scene_node *root, *part;
    wl_list_for_each_reverse(root, &g->scene->tree.children, link) {
        struct rift_window_scene *win = root->data;
        if (!root->enabled || !win || win==g->drag_source) continue;
        double sx = x, sy = y;
        scene_coords(win, &sx, &sy);
        wl_list_for_each_reverse(part, &win->root->children, link) {
            if (part == &win->content->node) {
                // Check the visible border before rounded content, but after
                // popups and any window higher in this same scene order.
                if (frame && win->floating && (*edges=float_edges(win,x,y))) {
                    *frame=win;
                    return NULL;
                }
                if (!pixman_region32_contains_point(&win->shape, floor(x), floor(y), NULL)) continue;
            }
            struct wlr_scene_node *hit = wlr_scene_node_at(part, sx, sy, NULL, NULL);
            if (!hit || hit->type != WLR_SCENE_NODE_BUFFER) continue;
            struct wlr_scene_surface *ss = wlr_scene_surface_try_from_buffer(wlr_scene_buffer_from_node(hit));
            if (ss) return ss->surface;
        }
    }
    return NULL;
}

struct wlr_surface *rift_surface_at(struct rift_output *g, double x, double y) {
    return scene_hit(g,x,y,NULL,NULL);
}

struct rift_window_scene *rift_float_edge_at(struct rift_output *g, double x, double y, unsigned *edges) {
    struct rift_window_scene *win = NULL;
    *edges=0;
    scene_hit(g,x,y,&win,edges);
    return win;
}

bool rift_surface_coords(struct wlr_surface *s, double *x, double *y) {
    double ox = 0, oy = 0;
    while (s && s->mapped) {
        struct wlr_subsurface *sub = wlr_subsurface_try_from_wlr_surface(s);
        if (!sub) break;
        ox += sub->current.x;
        oy += sub->current.y;
        s = sub->parent;
    }
    if (!s || !s->mapped) return false;
    struct wlr_xdg_surface *xdg = wlr_xdg_surface_try_from_wlr_surface(s);
    struct wlr_scene_tree *tree = xdg ? xdg->data : NULL;
    int lx, ly;
    if (!tree || !wlr_scene_node_coords(&tree->node, &lx, &ly)) return false;
    struct wlr_scene_node *node = &tree->node;
    while (node->parent && node->parent->node.parent) node = &node->parent->node;
    const struct rift_window_scene *win = node->data;
    if (!win) return false;
    scene_coords(win, x, y);
    *x -= ox + lx - xdg->geometry.x;
    *y -= oy + ly - xdg->geometry.y;
    return true;
}
struct paint {
    struct wl_list feedback;
    struct feedback_sample *current;
    struct wlr_render_pass *pass;
    const pixman_region32_t *damage;
    struct rift_window_scene *win;
    bool content, surface_opaque, offscreen;
    const pixman_region32_t *surface_opaque_part;
};
static float border_alpha(const struct rift_window_scene *win) {
    return (win->border_color & 255) / 255.f * win->opacity;
}
static bool hits_dst(const pixman_region32_t *clip, struct wlr_box dst) {
    pixman_box32_t box = {dst.x, dst.y, dst.x+dst.width, dst.y+dst.height};
    return pixman_region32_contains_rectangle(clip, &box) != PIXMAN_REGION_OUT;
}
static void add_texture(struct paint *p, const struct wlr_render_texture_options *opt) {
    feedback_coverage_masked(&p->feedback,p->current,opt->dst_box,opt->clip,*opt->alpha,
        p->surface_opaque,p->surface_opaque_part);
    wlr_render_pass_add_texture(p->pass,opt);
}
static bool paint_texture(struct paint *p, struct wlr_render_texture_options opt) {
    // Don't report feedback (or submit a texture operation) for a surface
    // whose actual destination doesn't intersect the current repair region.
    if (*opt.alpha <= 0.f || !hits_dst(p->damage, opt.dst_box)) return false;
    bool sampled = false;
    if (!p->content) {
        opt.clip = p->damage;
        add_texture(p,&opt);
        return true;
    }
    const struct rift_window_scene *win = p->win;
    const struct rift_outline *a = &win->outline;
    pixman_region32_t clip;
    pixman_region32_init(&clip);
    opt.clip = &clip;
    pixman_region32_intersect(&clip, p->damage, win->outline_valid ? &a->core : &win->shape);
    if (hits_dst(&clip, opt.dst_box)) { add_texture(p,&opt); sampled = true; }
    const float alpha = *opt.alpha, border = border_alpha(win);
    if (win->outline_valid) for (size_t i = 0; i < a->count; ++i) {
        const struct rift_fringe *f = &a->fringe[i];
        float covered = alpha * rift_outline_content_alpha(f->outer, f->ring, border);
        if (covered <= 0.f) continue;
        pixman_region32_intersect(&clip, p->damage, &f->clip);
        if (!hits_dst(&clip, opt.dst_box)) continue;
        sampled = true;
        opt.alpha = &covered;
        add_texture(p,&opt);
    }
    pixman_region32_fini(&clip);
    return sampled;
}
static void paint_surface(struct wlr_scene_buffer *buf, int x, int y, void *data) {
    struct paint *p = data;
    struct wlr_scene_surface *ss = wlr_scene_surface_try_from_buffer(buf);
    if (!ss || !buf->buffer) return;
    struct wlr_texture *tex = wlr_surface_get_texture(ss->surface);
    if (!tex) return;
    const struct rift_window_scene *win = p->win;
    float alpha = buf->opacity * (p->content ? win->opacity : 1.f);
    // Iteration starts at the tile part, so x and y omit the root origin.
    const double scale = win->content_scale;
    const int left = win->x + lround(x*scale), top = win->y + lround(y*scale);
    const int w = lround((x+buf->dst_width)*scale) - lround(x*scale);
    const int h = lround((y+buf->dst_height)*scale) - lround(y*scale);
    if (w > 0 && h > 0) {
        if (!p->offscreen && p->content) remember_root(p->win,ss,buf,(struct wlr_box){left,top,w,h},alpha);
        if (!p->offscreen) p->current=feedback_take(ss->surface);
        // The surface-local opaque region includes format-implied opacity
        // (e.g. XRGB) and protocol-declared opaque pixels. A globally opaque
        // draw does not imply the texture is opaque. For partial regions only
        // translate at exact logical size; decline to subtract during scaling.
        pixman_region32_t part;
        const struct wlr_surface *surface=ss->surface;
        if(alpha>=1.f && !wl_list_empty(&p->feedback)) {
            const pixman_box32_t bounds={0,0,surface->current.width,surface->current.height};
            p->surface_opaque=pixman_region32_contains_rectangle(&surface->opaque_region,&bounds)==PIXMAN_REGION_IN;
            if(!p->surface_opaque && scale==1. && w==bounds.x2 && h==bounds.y2 &&
                    pixman_region32_not_empty(&surface->opaque_region)) {
                pixman_region32_init(&part);
                pixman_region32_copy(&part,&surface->opaque_region);
                pixman_region32_translate(&part,left,top);
                p->surface_opaque_part=&part;
            }
        }
        paint_texture(p, (struct wlr_render_texture_options){
            .texture = tex, .src_box = buf->src_box,
            .dst_box = {left, top, w, h},
            .alpha = &alpha, .filter_mode = buf->filter_mode,
            .transform = wlr_output_transform_invert(buf->transform),
        });
        p->surface_opaque=false;
        if(p->surface_opaque_part){pixman_region32_fini(&part);p->surface_opaque_part=NULL;}
        if (p->current) {
            wl_list_insert(&p->feedback,&p->current->link);
            p->current=NULL;
        }
    }
}
// Paint a tile's content, then its ring, then its native popup subtrees.
// Do not run a global border pass: it would paint over higher windows' popups.
static void paint_effect(struct rift_output *g, struct paint *p) {
    const struct rift_window_scene *win = p->win;
    if (!g->effect || win->edge_to_edge || win->opacity == 0.f) return;
    struct wlr_fbox source = {0};
    if (g->effect_animated) {
        const unsigned frame = win->effect_frame;
        source = (struct wlr_fbox){(frame % RIFT_EFFECT_GRID) * RIFT_EFFECT_CELL + 1,
            (frame / RIFT_EFFECT_GRID) * RIFT_EFFECT_CELL + 1, RIFT_EFFECT_CELL - 2, RIFT_EFFECT_CELL - 2};
    }
    paint_texture(p, (struct wlr_render_texture_options){
        .texture = g->effect, .src_box = source, .dst_box = {win->x, win->y, win->width, win->height},
        .alpha = &win->opacity,
    });
}
static void paint_ring(struct paint *p, const pixman_region32_t *region, float a) {
    pixman_region32_t clip;
    pixman_region32_init(&clip);
    pixman_region32_intersect(&clip, region, p->damage);
    if (pixman_region32_not_empty(&clip)) {
        const struct rift_window_scene *win = p->win;
        uint32_t c = win->border_color;
        feedback_coverage(&p->feedback,NULL,(struct wlr_box){win->x,win->y,win->width,win->height},&clip,a);
        wlr_render_pass_add_rect(p->pass, &(struct wlr_render_rect_options){
            .box = {win->x, win->y, win->width, win->height}, .clip = &clip,
            .color = {((c>>24)&255)/255.f*a, ((c>>16)&255)/255.f*a, ((c>>8)&255)/255.f*a, a},
        });
    }
    pixman_region32_fini(&clip);
}
static void paint_border(struct paint *p) {
    const struct rift_window_scene *win = p->win;
    const float alpha = border_alpha(win);
    if (!win->border_width || alpha <= 0.f) return;
    if (win->outline_valid) {
        for (unsigned i = 1; i <= RIFT_COVERAGE_STEPS; ++i)
            if (pixman_region32_not_empty(&win->outline.ring[i]))
                paint_ring(p, &win->outline.ring[i], alpha * i / RIFT_COVERAGE_STEPS);
    } else {
        // Preserve the binary ring if allocating coverage groups failed.
        const int d = win->border_width;
        int r = RIFT_CORNER_RADIUS;
        if (win->width/2 < r) r = win->width/2;
        if (win->height/2 < r) r = win->height/2;
        pixman_region32_t clip;
        pixman_region32_init(&clip);
        rounded(&clip, win->x+d, win->y+d, win->width-2*d, win->height-2*d, r > d ? r-d : 0);
        pixman_region32_subtract(&clip, &win->shape, &clip);
        paint_ring(p, &clip, alpha);
        pixman_region32_fini(&clip);
    }
}
static void paint_window(struct rift_output *g, struct paint *p, struct rift_window_scene *win) {
    if (!win || !win->root->node.enabled) return;
    p->win = win;
    struct wlr_scene_node *part;
    wl_list_for_each(part, &win->root->children, link) {
        if (!part->enabled) continue;
        p->content = part == &win->content->node;
        // All tile content/effects/borders are clipped to this tile.
        // Popups are separate parts and can extend outside it.
        if (p->content && pixman_region32_contains_rectangle(p->damage,
                pixman_region32_extents(&win->shape)) == PIXMAN_REGION_OUT) continue;
        wlr_scene_node_for_each_buffer(part, paint_surface, p);
        if (p->content) {
            paint_effect(g, p);
            paint_border(p);
        }
    }
}
static void paint_windows(struct rift_output *g, struct paint *p) {
    struct wlr_scene_node *root;
    wl_list_for_each(root, &g->scene->tree.children, link) {
        struct rift_window_scene *win = root->data;
        if (win!=g->drag_source) paint_window(g,p,win);
    }
    paint_window(g,p,g->drag_source);
}
static void paint_drop_outline(struct rift_output *g, struct paint *p) {
    const struct wlr_box box=drop_box(g);
    const uint32_t color=g->drop_color;
    for(unsigned layer=0;layer<2;++layer) {
        struct wlr_box edges[4];
        const unsigned n=layer ? drop_edges(box,7,3,edges) : drop_edges(box,6,5,edges);
        for(unsigned i=0;i<n;++i) if(hits_dst(p->damage,edges[i])) {
            feedback_coverage(&p->feedback,NULL,edges[i],p->damage,1);
            wlr_render_pass_add_rect(p->pass,&(struct wlr_render_rect_options){
                .box=edges[i], .clip=p->damage, .color={layer?(color>>24)/255.f:.035f,
                    layer?((color>>16)&255)/255.f:.035f,layer?((color>>8)&255)/255.f:.035f,1},
            });
        }
    }
}
// Build before swapping: a failed upload leaves the previous strip intact.
static bool replace_strip(struct rift_output *g, struct wlr_texture **tex,
        pixman_region32_t **opaque,const uint32_t *argb, struct wlr_box old, struct wlr_box next_box) {
    struct wlr_texture *next = argb ? wlr_texture_from_pixels(g->renderer,
        DRM_FORMAT_ARGB8888, next_box.width * 4, next_box.width, next_box.height, argb) : NULL;
    if (argb && !next) return false;
    struct wlr_damage_ring *ring = &g->viewport->damage_ring;
    if (*tex) {
        wlr_damage_ring_add_box(ring, &old);
        wlr_texture_destroy(*tex);
    }
    *tex = next;
    feedback_strip_free(opaque);
    *opaque=feedback_strip_mask(argb,next_box.width,next_box.height);
    if (next) wlr_damage_ring_add_box(ring, &next_box);
    wlr_output_schedule_frame(g->output);
    return true;
}
bool rift_output_panel(struct rift_output *g, const uint32_t *argb, int w, int h, int y) {
    if (!replace_strip(g, &g->panel, &g->panel_opaque,argb, (struct wlr_box){0,g->panel_y,g->panel_w,g->panel_h},
            (struct wlr_box){0,y,w,h})) return false;
    g->panel_y = y; g->panel_w = w; g->panel_h = h;
    return true;
}
static void damage_toast_parts(struct rift_output *g) {
    if(!g->viewport)return;
    for(unsigned i=0;i<g->toast_count;++i) {
        const struct rift_toast_part *p=&g->toast_parts[i];
        if(p->alpha>0)wlr_damage_ring_add_box(&g->viewport->damage_ring,&(struct wlr_box){p->x,p->y,p->w,p->h});
    }
}
void rift_output_toast_parts(struct rift_output *g,const struct rift_toast_part *parts,unsigned count) {
    if(!g->toast || !g->viewport || count>RIFT_TOAST_PARTS)return;
    bool same=count==g->toast_count;
    for(unsigned i=0;i<count;++i) {
        const struct rift_toast_part *q=&parts[i],*p=&g->toast_parts[i];
        if(q->sx<0||q->sy<0||q->w<1||q->h<1||q->sx>g->toast_w-q->w||q->sy>g->toast_h-q->h)return;
        if(p->sx!=q->sx||p->sy!=q->sy||p->x!=q->x||p->y!=q->y||p->w!=q->w||p->h!=q->h||
           p->radius!=q->radius||p->alpha!=q->alpha)same=false;
    }
    if(same)return;
    damage_toast_parts(g);
    for(unsigned i=0;i<count;++i)g->toast_parts[i]=parts[i];
    g->toast_count=count;damage_toast_parts(g);wlr_output_schedule_frame(g->output);
}
int rift_toast_at(const struct rift_output *g,double x,double y) {
    if(!g->toast)return -1;
    // Last-painted card is topmost when two moving card boxes overlap.
    for(int i=(int)g->toast_count-1;i>=0;--i) {
        const struct rift_toast_part *p=&g->toast_parts[i];
        const double xx=x-p->x,yy=y-p->y;
        if(p->alpha<=0 || xx<0 || xx>=p->w || yy<0 || yy>=p->h)continue;
        const double r=fmin(p->radius,fmin(p->w,p->h)*.5);
        const double dx=fmax(fmax(r-xx,xx-(p->w-r)),0);
        const double dy=fmax(fmax(r-yy,yy-(p->h-r)),0);
        if(dx*dx+dy*dy<=r*r)return i;
    }
    return -1;
}
bool rift_output_toast(struct rift_output *g,const uint32_t *argb,int w,int h,int x,int y) {
    damage_toast_parts(g);
    if (!replace_strip(g,&g->toast,&g->toast_opaque,argb,(struct wlr_box){g->toast_x,g->toast_y,g->toast_w,g->toast_h},
                       (struct wlr_box){x,y,w,h})) return false;
    g->toast_x=x;g->toast_y=y;g->toast_w=w;g->toast_h=h;
    g->toast_count=argb?1:0;
    if(argb)g->toast_parts[0]=(struct rift_toast_part){0,0,w,h,x,y,0,1.f};
    return true;
}
bool rift_output_overlay(struct rift_output *g, const uint32_t *argb, int w, int h, int x, int y) {
    if (!replace_strip(g, &g->overlay, &g->overlay_opaque,argb, (struct wlr_box){g->overlay_x,g->overlay_y,g->overlay_w,g->overlay_h},
            (struct wlr_box){x,y,w,h})) return false;
    g->overlay_x = x; g->overlay_y = y; g->overlay_w = w; g->overlay_h = h;
    return true;
}
// Called before the next paint. Keep the rasterized text/texture and damage
// only its bounds; there is no animation clock when the fade has finished.
void rift_overlay_opacity(struct rift_output *g, float opacity) {
    if (!g->overlay || g->overlay_opacity == opacity) return;
    g->overlay_opacity = opacity;
    wlr_damage_ring_add_box(&g->viewport->damage_ring,
        &(struct wlr_box){g->overlay_x,g->overlay_y,g->overlay_w,g->overlay_h});
}
struct wallpaper_buffer {
    struct wlr_buffer base;
    cairo_surface_t *surface;
};
static void wallpaper_buffer_destroy(struct wlr_buffer *base) {
    struct wallpaper_buffer *buffer = wl_container_of(base, buffer, base);
    cairo_surface_destroy(buffer->surface);
    free(buffer);
}
static bool wallpaper_buffer_data(struct wlr_buffer *base, uint32_t flags,
        void **pixels, uint32_t *format, size_t *stride) {
    (void)flags;
    struct wallpaper_buffer *buffer = wl_container_of(base, buffer, base);
    *pixels = cairo_image_surface_get_data(buffer->surface);
    *format = DRM_FORMAT_XRGB8888;
    *stride = cairo_image_surface_get_stride(buffer->surface);
    return true;
}
static void wallpaper_buffer_end(struct wlr_buffer *base) { (void)base; }
static struct wlr_buffer *wallpaper_buffer_create(cairo_surface_t *surface) {
    static const struct wlr_buffer_impl impl = {
        .destroy = wallpaper_buffer_destroy,
        .begin_data_ptr_access = wallpaper_buffer_data,
        .end_data_ptr_access = wallpaper_buffer_end,
    };
    if (cairo_surface_status(surface) != CAIRO_STATUS_SUCCESS) return NULL;
    struct wallpaper_buffer *buffer = calloc(1, sizeof(*buffer));
    if (!buffer) return NULL;
    cairo_surface_flush(surface);
    buffer->surface = cairo_surface_reference(surface);
    wlr_buffer_init(&buffer->base, &impl,
        cairo_image_surface_get_width(surface), cairo_image_surface_get_height(surface));
    return &buffer->base;
}
struct wlr_texture *rift_wallpaper_upload(struct rift_output *g, cairo_surface_t *surface) {
    // Vulkan keeps its own texture and samples the original as before.
    if (!wlr_renderer_is_pixman(g->renderer))
        return wlr_texture_from_pixels(g->renderer, DRM_FORMAT_XRGB8888,
            cairo_image_surface_get_stride(surface), cairo_image_surface_get_width(surface),
            cairo_image_surface_get_height(surface), cairo_image_surface_get_data(surface));
    // Pixman can sample the already decoded pixels. The texture holds a buffer
    // lock; dropping the producer reference does not copy or free those pixels.
    struct wlr_buffer *buffer = wallpaper_buffer_create(surface);
    if (!buffer) return NULL;
    struct wlr_texture *texture = wlr_texture_from_buffer(g->renderer, buffer);
    wlr_buffer_drop(buffer);
    return texture;
}
void rift_wallpaper_destroy(struct wlr_texture *texture) {
    if (texture) wlr_texture_destroy(texture);
}
static void damage_wallpaper(struct rift_output *g) {
    if (!g->output) return;
    wlr_damage_ring_add_whole(&g->viewport->damage_ring);
    rift_schedule_frame(g);
}
void rift_output_wallpaper(struct rift_output *g, struct wlr_texture *texture, uint32_t color) {
    const bool changed = texture || g->wallpaper || (color>>8) != (g->wallpaper_color>>8);
    rift_wallpaper_destroy(g->wallpaper);
    g->wallpaper = texture;
    g->wallpaper_color = color;
    if (changed && !g->wallpaper_hidden) damage_wallpaper(g);
}
void rift_output_wallpaper_hidden(struct rift_output *g, bool hidden) {
    if (g->wallpaper_hidden == hidden) return;
    g->wallpaper_hidden = hidden;
    if (g->wallpaper || (g->wallpaper_color>>8)) damage_wallpaper(g);
}
static void paint_wallpaper(struct rift_output *g, struct wlr_render_pass *pass, pixman_region32_t *damage) {
    const struct wlr_box dst = {0, 0, g->output->width, g->output->height};
    struct wlr_texture *texture = g->wallpaper_hidden ? NULL : g->wallpaper;
    if (!texture) {
        const uint32_t c = g->wallpaper_hidden ? 0 : g->wallpaper_color;
        wlr_render_pass_add_rect(pass, &(struct wlr_render_rect_options){
            .box = dst, .color = {(c>>24)/255.f, ((c>>16)&255)/255.f, ((c>>8)&255)/255.f, 1},
            .clip = damage, .blend_mode = WLR_RENDER_BLEND_MODE_NONE,
        });
        return;
    }
    // Cover: crop in source coordinates, then sample the original texture
    // directly into the damaged pixels. No output-sized intermediate buffer.
    const double scale = fmax((double)dst.width/texture->width, (double)dst.height/texture->height);
    const double w = fmin(texture->width, dst.width/scale), h = fmin(texture->height, dst.height/scale);
    wlr_render_pass_add_texture(pass, &(struct wlr_render_texture_options){
        .texture = texture, .dst_box = dst, .clip = damage,
        .src_box = {(texture->width-w)/2, (texture->height-h)/2, w, h},
        .blend_mode = WLR_RENDER_BLEND_MODE_NONE,
    });
}
static void paint_desktop(struct rift_output *g,struct paint *p,pixman_region32_t *damage) {
    struct wlr_render_pass *pass=p->pass;
    paint_wallpaper(g, pass, damage);
    paint_windows(g, p);
    paint_ghosts(g,pass,damage);
    paint_drop_outline(g,p);
    // A ghost/effect can have per-pixel transparency and no retained
    // CPU opacity map. Never assume they erase lower presentation samples.
    if (g->panel) feedback_strip_cover(&p->feedback,g->panel_opaque,
        (struct wlr_box){0,0,g->panel_w,g->panel_h},
        (struct wlr_box){0,g->panel_y,g->panel_w,g->panel_h},damage,1);
    if (g->overlay) feedback_strip_cover(&p->feedback,g->overlay_opaque,
        (struct wlr_box){0,0,g->overlay_w,g->overlay_h},
        (struct wlr_box){g->overlay_x,g->overlay_y,g->overlay_w,g->overlay_h},damage,g->overlay_opacity);
    if (g->panel) wlr_render_pass_add_texture(pass, &(struct wlr_render_texture_options){
        .texture = g->panel, .dst_box = {0, g->panel_y, g->panel_w, g->panel_h}, .clip = damage,
    });
    if (g->overlay) wlr_render_pass_add_texture(pass, &(struct wlr_render_texture_options){
        .texture = g->overlay, .alpha = &g->overlay_opacity, .dst_box = {g->overlay_x,g->overlay_y,g->overlay_w,g->overlay_h}, .clip = damage,
    });
    if (g->toast) for(unsigned i=0;i<g->toast_count;++i) {
        const struct rift_toast_part *t=&g->toast_parts[i];
        if(t->alpha<=0)continue;
        feedback_strip_cover(&p->feedback,g->toast_opaque,
            (struct wlr_box){t->sx,t->sy,t->w,t->h},
            (struct wlr_box){t->x,t->y,t->w,t->h},damage,t->alpha);
        wlr_render_pass_add_texture(pass,&(struct wlr_render_texture_options){
            .texture=g->toast,.alpha=&t->alpha,.src_box={t->sx,t->sy,t->w,t->h},
            .dst_box={t->x,t->y,t->w,t->h},.clip=damage,
        });
    }
}

// Render immediately in the shortcut handler, before the next client commit.
// The dedicated buffer never enters the output swapchain and is never reused
// for writes. No presentation feedback or close-animation history is consumed.
struct wlr_buffer *rift_shot_snapshot(struct rift_output *g,int w,int h) {
    if (!g->output->swapchain) return NULL;
    struct wlr_buffer *b=wlr_allocator_create_buffer(g->allocator,w,h,&g->output->swapchain->format);
    if (!b) return NULL;
    struct wlr_render_pass *pass=wlr_renderer_begin_buffer_pass(g->renderer,b,NULL);
    if (pass) {
        pixman_region32_t all;
        pixman_region32_init_rect(&all,0,0,w,h);
        struct paint p={.pass=pass,.damage=&all,.offscreen=true};
        wl_list_init(&p.feedback);
        paint_desktop(g,&p,&all);
        pixman_region32_fini(&all);
        if (wlr_render_pass_submit(pass)) return b;
    }
    wlr_buffer_drop(b);
    return NULL;
}
static bool paint_output(struct rift_output *g) {
    // The compositor owns one untransformed scale-1 output. Keep the
    // scene's cropped surface geometry, stacking, damage ring and callbacks.
    struct wlr_damage_ring *ring = &g->viewport->damage_ring;
    // wlroots tracks commits in scene coordinates, but animation poses are
    // rendered in output coordinates. Main content and borders are clipped
    // to the tile. update_shape / unmap damage the old tile before moving.
    // Native popups can extend outside it: redraw conservatively while one
    // is transformed and once after it disappears (even if it was destroyed).
    bool popup = false;
    struct wlr_scene_node *node;
    wl_list_for_each(node, &g->scene->tree.children, link) {
        const struct rift_window_scene *win = node->data;
        if (!win || !node->enabled || !transformed(win)) continue;
        struct wlr_scene_node *part;
        wl_list_for_each(part, &win->root->children, link) {
            if (part != &win->content->node && part->enabled) { popup = true; break; }
        }
        if (popup) break;
        damage_window(win);
    }
    if (popup || g->transformed_popup) wlr_damage_ring_add_whole(ring);
    g->transformed_popup = popup;
    if (!g->output->needs_frame && !pixman_region32_not_empty(&ring->current)) return true;
    const uint64_t start=g->scroll_stats ? rift_scroll_stats_begin(g->scroll_stats) : 0;
    struct wlr_output_state state;
    wlr_output_state_init(&state);
    const uint32_t seq=g->output->commit_seq+1;
    struct wlr_buffer_pass_options opts={0};
    if (g->scroll_stats) {
        rift_trace(g->scroll_stats,RIFT_T_PAINT,seq,pixman_region32_not_empty(&ring->current),g->output->needs_frame,0);
        opts.timer=rift_trace_timer(g->scroll_stats,g->renderer,seq);
    }
    struct wlr_render_pass *pass = wlr_output_begin_render_pass(g->output, &state, opts.timer ? &opts : NULL);
    bool ok = false;
    if (pass) {
        pixman_region32_t damage;
        pixman_region32_init(&damage);
        wlr_output_state_set_damage(&state, &ring->current);
        wlr_damage_ring_rotate_buffer(ring, state.buffer, &damage);
        struct paint p = {.pass=pass, .damage=&damage};
        wl_list_init(&p.feedback);
        if (!rift_shot_paint(g,pass,&damage)) paint_desktop(g,&p,&damage);
        if (!rift_shot_hide_cursor(g))
            wlr_output_add_software_cursors_to_render_pass(g->output, pass, &damage);
        ok = wlr_render_pass_submit(pass);
        feedback_arm(&p.feedback,g->output,ok);
        if (ok) {
            if (g->scroll_stats) {
                rift_trace(g->scroll_stats,RIFT_T_SUBMIT,seq,0,0,0);
                rift_trace_fence(g->scroll_stats,state.buffer,seq);
            }
            ok = wlr_output_commit_state(g->output, &state);
            g->present_rejected=!ok;
        }
        feedback_commit_result(&p.feedback,ok);
        pixman_region32_fini(&damage);
    }
    if (g->shot) rift_shot_frame(g, ok ? &state : NULL);
    wlr_output_state_finish(&state);
    if (start && ok) rift_scroll_stats_end(g->scroll_stats,start);
    return ok;
}
bool rift_output_prepare_effect(struct rift_output *g, const char *source,
        const uint32_t *pixels, struct rift_prepared_effect *next) {
    *next = (struct rift_prepared_effect){0};
    if (!source) return true;
    if (!pixels) return false;
    next->source = strdup(source);
    if (next->source) next->texture = wlr_texture_from_pixels(g->renderer, DRM_FORMAT_ARGB8888,
        RIFT_EFFECT_SIZE * 4, RIFT_EFFECT_SIZE, RIFT_EFFECT_SIZE, pixels);
    if (!next->texture) {
        rift_output_discard_effect(next);
        return false;
    }
    next->animated = rift_effect_is_animated(source);
    return true;
}
void rift_output_discard_effect(struct rift_prepared_effect *next) {
    if (next->texture) wlr_texture_destroy(next->texture);
    free(next->source);
    *next = (struct rift_prepared_effect){0};
}
void rift_output_install_effect(struct rift_output *g, struct rift_prepared_effect *next) {
    if (g->effect) wlr_texture_destroy(g->effect);
    free(g->effect_source);
    g->effect = next->texture;
    g->effect_source = next->source;
    g->effect_animated = next->animated;
    *next = (struct rift_prepared_effect){0};
    if (g->viewport && g->output) {
        wlr_damage_ring_add_whole(&g->viewport->damage_ring);
        rift_schedule_frame(g);
    }
}
struct callback_scan { struct wlr_scene_output *out; unsigned count; };
static void count_callbacks(struct wlr_scene_buffer *buf, int x, int y, void *data) {
    (void)x;(void)y;
    struct callback_scan *s=data;
    struct wlr_scene_surface *ss=wlr_scene_surface_try_from_buffer(buf);
    if (ss && buf->primary_output==s->out)
        s->count += wl_list_length(&ss->surface->current.frame_callback_list);
}
bool rift_output_frame(struct rift_output *g) {
    g->present_rejected=false;
    if (!paint_output(g)) return false;
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    if (rift_trace_enabled(g->scroll_stats)) {
        struct callback_scan s={.out=g->viewport};
        wlr_scene_output_for_each_buffer(g->viewport,count_callbacks,&s);
        rift_trace(g->scroll_stats,RIFT_T_CALLBACKS,g->output->commit_seq,s.count,0,0);
    }
    wlr_scene_output_send_frame_done(g->viewport, &now);
    return true;
}
void rift_output_finish(struct rift_output *g) {
    rift_shot_finish(g);
    rift_scroll_stats_destroy(g->scroll_stats); g->scroll_stats=NULL;
    rift_wallpaper_destroy(g->wallpaper);
    if (g->effect) wlr_texture_destroy(g->effect);
    free(g->effect_source);
    if (g->panel) wlr_texture_destroy(g->panel);
    if (g->toast) wlr_texture_destroy(g->toast);
    if (g->overlay) wlr_texture_destroy(g->overlay);
    feedback_strip_free(&g->panel_opaque);
    feedback_strip_free(&g->overlay_opaque);
    feedback_strip_free(&g->toast_opaque);
    if (g->scene) wlr_scene_node_destroy(&g->scene->tree.node);
    if (g->layout) wlr_output_layout_destroy(g->layout);
    if (g->backend) wlr_backend_destroy(g->backend);
    if (g->allocator) wlr_allocator_destroy(g->allocator);
    if (g->renderer) wlr_renderer_destroy(g->renderer);
    rift_native_finish(g);
}
