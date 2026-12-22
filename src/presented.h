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

// A sampled destination can contribute even when its pixels are translucent.
// Only a proven opaque region can erase earlier clients' visible coverage.
static void feedback_coverage_masked(struct wl_list *list, struct feedback_sample *current,
        struct wlr_box dst,const pixman_region32_t *clip,float opacity,
        bool fully_opaque,const pixman_region32_t *opaque) {
    bool occludes=opacity>=1.f && (fully_opaque || opaque) && !wl_list_empty(list);
    if (!current && !occludes) return;
    pixman_region32_t covered;
    pixman_region32_init_rect(&covered,dst.x,dst.y,dst.width,dst.height);
    if (clip) pixman_region32_intersect(&covered,&covered,clip);
    if (current) pixman_region32_union(&current->area,&current->area,&covered);
    if (occludes) {
        if (!fully_opaque) pixman_region32_intersect(&covered,&covered,opaque);
        struct feedback_sample *s;
        wl_list_for_each(s,list,link) pixman_region32_subtract(&s->area,&s->area,&covered);
    }
    pixman_region32_fini(&covered);
}

static void feedback_coverage(struct wl_list *list, struct feedback_sample *current,
        struct wlr_box dst,const pixman_region32_t *clip,float opacity) {
    feedback_coverage_masked(list,current,dst,clip,opacity,true,NULL);
}

// Upload-time pixel scan for compositor-owned ARGB strips. Keep a bounded
// run list, merge it into a region once, and never read GPU pixels back.
// On allocation failure or pathological fragmentation conservatively decline
// to declare the strip opaque rather than inventing opaque pixels.
static pixman_region32_t *feedback_strip_mask(const uint32_t *pixels,int w,int h) {
    if (!pixels || w<=0 || h<=0) return NULL;
    enum { max_runs=8192 };
    pixman_box32_t *runs=NULL;
    unsigned n=0, cap=0;
    for (int y=0;y<h;++y) {
        const uint32_t *row=pixels+(size_t)y*w;
        for(int x=0;x<w;) {
            while(x<w && (row[x]>>24)!=255)++x;
            const int begin=x;
            while(x<w && (row[x]>>24)==255)++x;
            if(begin==x)break;
            if(n==max_runs){free(runs);return NULL;}
            if(n==cap){
                unsigned next=cap?cap*2:64;
                pixman_box32_t *r=realloc(runs,next*sizeof(*r));
                if(!r){free(runs);return NULL;}
                runs=r;cap=next;
            }
            runs[n++]=(pixman_box32_t){begin,y,x,y+1};
        }
    }
    pixman_region32_t *out=n?malloc(sizeof(*out)):NULL;
    if(out && !pixman_region32_init_rects(out,runs,n)){
        pixman_region32_fini(out);free(out);out=NULL;
    }
    free(runs);
    return out;
}
static void feedback_strip_free(pixman_region32_t **mask) {
    if(*mask){pixman_region32_fini(*mask);free(*mask);*mask=NULL;}
}
static void feedback_strip_cover(struct wl_list *list,const pixman_region32_t *mask,
        struct wlr_box src,struct wlr_box dst,const pixman_region32_t *clip,float opacity) {
    if(!mask || opacity<1.f || wl_list_empty(list))return;
    pixman_region32_t area;
    pixman_region32_init_rect(&area,src.x,src.y,src.width,src.height);
    pixman_region32_intersect(&area,&area,mask);
    pixman_region32_translate(&area,dst.x-src.x,dst.y-src.y);
    feedback_coverage_masked(list,NULL,dst,clip,opacity,false,&area);
    pixman_region32_fini(&area);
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
