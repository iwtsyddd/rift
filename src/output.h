// The output/scene headers use C99 array parameters that aren't valid C++.
#pragma once
#include <stdbool.h>
#include <pixman.h>
#include <wayland-server-core.h>
#include "outline.h"
#ifdef __cplusplus
extern "C" {
#endif
struct rift_window_scene;
struct wlr_xdg_surface;
struct wlr_output;
struct wlr_surface;
struct wl_surface;
struct wlr_output_layout;
#define RIFT_TOAST_PARTS 5
struct rift_toast_part {
    int sx,sy,w,h,x,y,radius;
    float alpha;
};
struct rift_output {
    struct rift_screenshot *shot;
    struct rift_ghost *ghosts;
    struct rift_scroll_stats *scroll_stats;
    struct wlr_backend *backend, *input;
    struct wlr_session *session;
    struct wl_signal *activation, *input_added, *input_destroy;
    bool native, present_rejected;
    struct rift_window_scene *drag_source;
    int drop_x, drop_y, drop_w, drop_h;
    uint32_t drop_color;
    struct wlr_renderer *renderer;
    struct wlr_allocator *allocator;
    struct wlr_scene *scene;
    struct wlr_output_layout *layout;
    struct wlr_output *output;
    struct wlr_scene_output *viewport;
    struct wlr_texture *panel, *overlay, *wallpaper;
    pixman_region32_t *panel_opaque, *overlay_opaque, *toast_opaque;
    uint32_t wallpaper_color;
    bool wallpaper_hidden;
    bool transformed_popup; // last paint included an unclipped popup in an animation
    struct wlr_texture *effect;
    char *effect_source;
    bool effect_animated;
    int panel_y, panel_w, panel_h;
    int overlay_x, overlay_y, overlay_w, overlay_h;
    float overlay_opacity;
    struct wlr_texture *toast;
    int toast_x, toast_y, toast_w, toast_h;
    unsigned toast_count;
    struct rift_toast_part toast_parts[RIFT_TOAST_PARTS];
    struct wl_signal *frame, *request_state, *destroy, *backend_destroy, *output_added;
};
bool rift_output_init(struct rift_output *, struct wl_display *, const char *renderer, bool native);
bool rift_output_start(struct rift_output *, struct wl_display *);
bool rift_output_rebind(struct rift_output *, struct wl_display *, struct wlr_output *);
struct wl_signal *rift_output_destroy_signal(struct wlr_output *);
void rift_output_detach(struct rift_output *);
bool rift_output_resize(struct rift_output *, void *event);
void rift_output_size(struct rift_output *, int *w, int *h);
// Position the window-geometry origin, not the wl_surface buffer origin.
struct rift_window_scene {
    struct wlr_scene_tree *root, *content;
    struct rift_output *output;
    pixman_region32_t shape; // binary input shape, in output coordinates
    struct rift_outline outline; // painted coverage; never used for input
    bool outline_valid;
    int x, y, width, height, border_width;
    bool edge_to_edge, floating;
    uint32_t border_color;
    struct wlr_surface *main_surface;
    bool keep_ghost;
    struct rift_ghost *last_frame;
    double content_scale; // uniform visual zoom; resizing a tile only clips
    float opacity;
    unsigned effect_frame;
};
bool rift_window_create(struct rift_output *, struct wlr_xdg_surface *, struct rift_window_scene *);
void rift_window_place(struct rift_window_scene *, struct wlr_xdg_surface *,
    bool visible, int scene_x, int scene_y, int clip_width, int clip_height,
    int x, int y, int width, int height, double scale);
void rift_window_style(struct rift_window_scene *, bool edge_to_edge, int border_width, uint32_t color);
void rift_window_stack(struct rift_window_scene *, bool floating);
void rift_window_effect_phase(struct rift_window_scene *, float phase);
void rift_window_opacity(struct rift_window_scene *, float opacity);
void rift_schedule_frame(struct rift_output *);
void rift_damage_all(struct rift_output *);
void rift_drag_source(struct rift_output *, struct rift_window_scene *);
void rift_drop_outline(struct rift_output *, int x, int y, int w, int h, uint32_t color);
void rift_window_destroy(struct rift_window_scene *);
struct wlr_scene_tree *rift_popup_create(struct wlr_scene_tree *parent, struct wlr_xdg_surface *);
struct wl_signal *rift_tree_destroy_signal(struct wlr_scene_tree *);
struct rift_cursor_image;
struct rift_cursor_image *rift_cursor_create(struct rift_output *);
void rift_cursor_move(struct rift_cursor_image *, double x, double y);
void rift_cursor_shape(struct rift_cursor_image *, const char *name);
void rift_cursor_surface(struct rift_cursor_image *, struct wlr_surface *, int x, int y);
void rift_cursor_destroy(struct rift_cursor_image *);
struct wl_surface *rift_parent_surface(struct rift_output *);
struct wlr_surface *rift_surface_at(struct rift_output *, double x, double y);
// Topmost visible floating frame at a draggable edge, never through a popup.
struct rift_window_scene *rift_float_edge_at(struct rift_output *, double x, double y, unsigned *edges);
// Convert presented output coordinates to surface-local coordinates, even
// outside the surface during an implicit grab.
bool rift_surface_coords(struct wlr_surface *, double *x, double *y);
bool rift_output_panel(struct rift_output *, const uint32_t *argb, int w, int h, int y);
bool rift_output_overlay(struct rift_output *, const uint32_t *argb, int w, int h, int x, int y);
void rift_output_toast_parts(struct rift_output *,const struct rift_toast_part *,unsigned count);
int rift_toast_at(const struct rift_output *,double x,double y);
bool rift_output_toast(struct rift_output *, const uint32_t *argb, int w, int h, int x, int y);
void rift_overlay_opacity(struct rift_output *, float opacity);
// Prepare without changing the current wallpaper; publish it only on a valid reload.
struct _cairo_surface;
struct wlr_texture *rift_wallpaper_upload(struct rift_output *, struct _cairo_surface *);
void rift_wallpaper_destroy(struct wlr_texture *);
void rift_output_wallpaper(struct rift_output *, struct wlr_texture *, uint32_t color);
void rift_output_wallpaper_hidden(struct rift_output *, bool hidden);
// Renderer resources are prepared without touching the currently installed effect.
struct rift_prepared_effect {
    struct wlr_texture *texture;
    char *source;
    bool animated;
};
bool rift_output_prepare_effect(struct rift_output *, const char *glsl,
    const uint32_t *pixels, struct rift_prepared_effect *);
void rift_output_discard_effect(struct rift_prepared_effect *);
void rift_output_install_effect(struct rift_output *, struct rift_prepared_effect *);
bool rift_output_frame(struct rift_output *);
void rift_output_finish(struct rift_output *);
#ifdef __cplusplus
}
#endif
