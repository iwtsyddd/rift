// Included by output.c after rounded(). The buffer lock, not the client
// Window or wl_surface, owns this cached image. No CPU readback is needed.
struct rift_ghost {
    struct rift_output *out;
    struct rift_ghost *next;
    struct wlr_client_buffer *buf;
    struct wlr_fbox src;
    enum wl_output_transform transform;
    enum wlr_scale_filter_mode filter;
    struct wlr_box base_tile, base_dst, tile, dst;
    float base_alpha, alpha;
};
static void remember_root(struct rift_window_scene *win, struct wlr_scene_surface *ss,
        struct wlr_scene_buffer *scene, struct wlr_box dst, float alpha) {
    if (!win->keep_ghost || ss->surface!=win->main_surface) return;
    struct wlr_client_buffer *b=ss->surface->buffer;
    if (!b || !b->texture || (uint64_t)b->base.width*b->base.height > 4*1024*1024) {
        rift_ghost_enable(win,false); return;
    }
    struct rift_ghost *s=win->last_frame;
    if (!s && !(win->last_frame=s=calloc(1,sizeof(*s)))) return;
    if (s->buf!=b) {
        wlr_buffer_lock(&b->base);
        if (s->buf) wlr_buffer_unlock(&s->buf->base);
        s->buf=b;
    }
    s->out=win->output; s->src=scene->src_box; s->filter=scene->filter_mode;
    s->transform=wlr_output_transform_invert(scene->transform);
    s->tile=s->base_tile=(struct wlr_box){win->x,win->y,win->width,win->height};
    s->dst=s->base_dst=dst;
    s->alpha=s->base_alpha=alpha;
}
void rift_ghost_enable(struct rift_window_scene *win, bool enabled) {
    win->keep_ghost=enabled;
    if (!enabled && win->last_frame) {
        wlr_buffer_unlock(&win->last_frame->buf->base);
        free(win->last_frame); win->last_frame=NULL;
    }
}
static void ghost_damage(struct rift_ghost *s) {
    if (s->out->output) wlr_damage_ring_add_box(&s->out->viewport->damage_ring,&s->tile);
}
struct rift_ghost *rift_ghost_begin(struct rift_window_scene *win) {
    struct rift_ghost *s=win->last_frame;
    if (!s) return NULL;
    win->last_frame=NULL;
    s->next=s->out->ghosts;
    s->out->ghosts=s;
    ghost_damage(s);
    return s;
}
void rift_ghost_end(struct rift_ghost *s) {
    ghost_damage(s);
    struct rift_ghost **p=&s->out->ghosts;
    while (*p && *p!=s) p=&(*p)->next;
    if (*p) *p=s->next;
    wlr_buffer_unlock(&s->buf->base); free(s);
}
void rift_ghost_pose(struct rift_ghost *s, double scale, double dx, double dy, double opacity) {
    ghost_damage(s);
    const struct wlr_box b=s->base_tile,d=s->base_dst;
    s->tile=(struct wlr_box){b.x+lround(dx+b.width*(1-scale)*.5),b.y+lround(dy+b.height*(1-scale)*.5),
        fmax(1,lround(b.width*scale)),fmax(1,lround(b.height*scale))};
    s->dst=(struct wlr_box){s->tile.x+lround((d.x-b.x)*scale),s->tile.y+lround((d.y-b.y)*scale),
        fmax(1,lround(d.width*scale)),fmax(1,lround(d.height*scale))};
    s->alpha=s->base_alpha*opacity;
    ghost_damage(s);
}
static void paint_ghosts(struct rift_output *g, struct wlr_render_pass *pass, pixman_region32_t *damage) {
    for (struct rift_ghost *s=g->ghosts;s;s=s->next) {
        if (!s->buf->texture) continue;
        pixman_region32_t clip;
        pixman_region32_init(&clip);
        rounded(&clip,s->tile.x,s->tile.y,s->tile.width,s->tile.height,16);
        pixman_region32_intersect(&clip,&clip,damage);
        if (pixman_region32_not_empty(&clip))
            wlr_render_pass_add_texture(pass,&(struct wlr_render_texture_options){
                .texture=s->buf->texture,.dst_box=s->dst,.src_box=s->src,
                .transform=s->transform,.filter_mode=s->filter,.alpha=&s->alpha,.clip=&clip});
        pixman_region32_fini(&clip);
    }
}
