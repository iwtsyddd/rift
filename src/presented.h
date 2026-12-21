// Private to output.c. A buffer given to the renderer is not necessarily
// visible: a later tile, popup or shell layer may cover the entire repair.
// Track visible coverage only for clients actually asking for feedback.
struct feedback_sample {
    struct wl_list link;
    pixman_region32_t area;
    struct wlr_presentation_feedback *feedback;
    struct wl_listener present, destroy;
    uint32_t seq;
};

static void feedback_release(struct feedback_sample *s) {
    wl_list_remove(&s->link);
    wl_list_remove(&s->present.link);
    wl_list_remove(&s->destroy.link);
    wlr_presentation_feedback_destroy(s->feedback);
    free(s);
}

static void feedback_output_gone(struct wl_listener *listener,void *data) {
    (void)data;
    struct feedback_sample *s=wl_container_of(listener,s,destroy);
    feedback_release(s);
}

static void feedback_present(struct wl_listener *listener,void *data) {
    struct feedback_sample *s=wl_container_of(listener,s,present);
    const struct wlr_output_event_present *p=data;
    if (p->commit_seq!=s->seq) return;
    if (p->presented) {
        struct wlr_presentation_event event;
        wlr_presentation_event_from_output(&event,p);
        event.flags &= ~WLR_OUTPUT_PRESENT_ZERO_COPY; // every client image was composited
        wlr_presentation_feedback_send_presented(s->feedback,&event);
    }
    feedback_release(s);
}

static struct feedback_sample *feedback_take(struct wlr_surface *surface) {
    struct wlr_presentation_feedback *f=wlr_presentation_surface_sampled(surface);
    if (!f) return NULL;
    struct feedback_sample *s=calloc(1,sizeof(*s));
    if (!s) { wlr_presentation_feedback_destroy(f); return NULL; }
    s->feedback=f;
    pixman_region32_init(&s->area);
    return s;
}

static void feedback_coverage(struct wl_list *list, struct feedback_sample *current,
        struct wlr_box dst,const pixman_region32_t *clip,float opacity) {
    if (!current && (wl_list_empty(list) || opacity<1.f)) return;
    pixman_region32_t covered;
    pixman_region32_init_rect(&covered,dst.x,dst.y,dst.width,dst.height);
    if (clip) pixman_region32_intersect(&covered,&covered,clip);
    if (opacity>=1.f) {
        struct feedback_sample *s;
        wl_list_for_each(s,list,link) pixman_region32_subtract(&s->area,&s->area,&covered);
    }
    if (current) pixman_region32_union(&current->area,&current->area,&covered);
    pixman_region32_fini(&covered);
}

static void feedback_arm(struct wl_list *list,struct wlr_output *out,bool submitted) {
    struct feedback_sample *s,*tmp;
    wl_list_for_each_safe(s,tmp,list,link) {
        bool visible=submitted && pixman_region32_not_empty(&s->area);
        pixman_region32_fini(&s->area);
        if (!visible) { wl_list_remove(&s->link);wlr_presentation_feedback_destroy(s->feedback);free(s);continue; }
        // Arm *before* commit; an output backend may send synchronous feedback.
        s->seq=out->commit_seq+1;
        s->present.notify=feedback_present;s->destroy.notify=feedback_output_gone;
        wl_signal_add(&out->events.present,&s->present);wl_signal_add(&out->events.destroy,&s->destroy);
    }
}


// A successful commit may already have fired feedback synchronously. An
// unsuccessful commit must not leave requests armed for a future use of
// the same output serial. Detached entries live until feedback or teardown.
static void feedback_commit_result(struct wl_list *list,bool committed) {
    struct feedback_sample *s,*tmp;
    wl_list_for_each_safe(s,tmp,list,link) {
        if (!committed) { feedback_release(s);continue; }
        wl_list_remove(&s->link);
        wl_list_init(&s->link);
    }
}
