#define _POSIX_C_SOURCE 200809L
#include "scroll_stats.h"
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <wlr/types/wlr_output.h>

// Group reports by input activity, not by an arbitrary global FPS target.
// Idle time before/after a gesture is not a missed frame.
#define ACTIVE_NS UINT64_C(200000000)
struct rift_scroll_stats {
    struct wl_listener present, gone;
    uint64_t last_axis, prev_present, groups, bursts, discarded;
    struct metric { uint64_t n, sum, max; uint64_t bins[129]; } interval, work;
};
static uint64_t to_ns(struct timespec t) { return UINT64_C(1000000000)*t.tv_sec+t.tv_nsec; }
static uint64_t now_ns(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC,&t);
    return to_ns(t);
}
static void count(struct metric *m,uint64_t ns) {
    ++m->n; m->sum+=ns;
    if (ns>m->max) m->max=ns;
    uint64_t ms=(ns+999999)/1000000; ++m->bins[ms>128 ? 128 : ms];
}
static void metric(const char *label,const struct metric *m) {
    if (!m->n) { fprintf(stderr,"rift: scroll %s n=0\n",label);return; }
    uint64_t rank=m->n-m->n/20, n=0;
    unsigned i=0;
    for (;i<128;++i) { n+=m->bins[i]; if(n>=rank)break; }
    fprintf(stderr,"rift: scroll %s n=%"PRIu64" mean_ms=%.2f p95_ms=%s%u max_ms=%.2f\n",
            label,m->n,m->sum/(m->n*1e6), i==128 ? ">" : "<=", i==128 ? 127 : i,m->max/1e6);
}
static void present(struct wl_listener *l,void *data) {
    struct rift_scroll_stats *s=wl_container_of(l,s,present);
    const struct wlr_output_event_present *p=data;
    if (!s->last_axis || now_ns()-s->last_axis>ACTIVE_NS) { s->prev_present=0;return; }
    if (!p->presented) { ++s->discarded;return; }
    uint64_t t=to_ns(p->when);
    if (s->prev_present && t>s->prev_present) count(&s->interval,t-s->prev_present);
    s->prev_present=t;
}
static void detach(struct wl_listener *l,void *data) {
    (void)data;
    struct rift_scroll_stats *s=wl_container_of(l,s,gone);
    wl_list_remove(&s->present.link);wl_list_remove(&s->gone.link);s->gone.notify=NULL;
}
struct rift_scroll_stats *rift_scroll_stats_create(struct wlr_output *out) {
    const char *v=getenv("RIFT_SCROLL_STATS");
    if (!v || strcmp(v,"1")) return NULL;
    struct rift_scroll_stats *s=calloc(1,sizeof(*s));
    if (!s) return NULL;
    s->present.notify=present;s->gone.notify=detach;
    wl_signal_add(&out->events.present,&s->present);wl_signal_add(&out->events.destroy,&s->gone);
    return s;
}
void rift_scroll_stats_axis(struct rift_scroll_stats *s) {
    uint64_t t=now_ns();
    if (!s->last_axis || t-s->last_axis>ACTIVE_NS) { ++s->bursts;s->prev_present=0; }
    ++s->groups;s->last_axis=t;
}
uint64_t rift_scroll_stats_begin(struct rift_scroll_stats *s) {
    if (!s->last_axis) return 0;
    uint64_t t=now_ns(); return t-s->last_axis<=ACTIVE_NS ? t : 0;
}
void rift_scroll_stats_end(struct rift_scroll_stats *s,uint64_t start) {
    count(&s->work,now_ns()-start);
}
void rift_scroll_stats_destroy(struct rift_scroll_stats *s) {
    if (!s) return;
    if (s->gone.notify) detach(&s->gone,NULL);
    fprintf(stderr,"rift: scroll axis_frames=%"PRIu64" bursts=%"PRIu64" discarded=%"PRIu64"\n",
            s->groups,s->bursts,s->discarded);
    metric("present_interval",&s->interval);metric("render_commit_wall",&s->work);
    free(s);
}
