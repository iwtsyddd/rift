#define _POSIX_C_SOURCE 200809L
#include "scroll_stats.h"
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <linux/dma-buf.h>
#include <linux/sync_file.h>
#include <wlr/types/wlr_buffer.h>
#include <wlr/render/dmabuf.h>
#include <wlr/types/wlr_output.h>
#include <wlr/render/wlr_renderer.h>

// Group reports by input activity, not by an arbitrary global FPS target.
// Idle time before/after a gesture is not a missed frame.
#define ACTIVE_NS UINT64_C(200000000)
struct rift_scroll_stats {
    struct wl_listener present, gone, needs;
    struct record { uint64_t t, a, b, c; uint32_t event, seq; } *trace;
    uint32_t used; uint64_t lost;
    struct timer_slot { struct wlr_render_timer *timer; uint32_t seq; bool pending; } timers[4];
    bool no_timer;
    struct wl_event_loop *loop;
    struct fence_watch {
        struct rift_scroll_stats *s;
        struct wl_event_source *source;
        int fd;
        uint32_t seq;
    } fences[8];
    uint64_t no_fence, no_dmabuf, failed_export, saturated_fence;
    uint64_t last_axis, prev_present, groups, bursts, discarded;
    struct metric { uint64_t n, sum, max; uint64_t bins[129]; } interval, work;
};
static uint64_t to_ns(struct timespec t) { return UINT64_C(1000000000)*t.tv_sec+t.tv_nsec; }
static uint64_t now_ns(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC,&t);
    return to_ns(t);
}
// Bounded and buffered: no file I/O, fence waits, synthetic wakeups or
// client identifiers in the frame path. Emit the timeline only on shutdown.
#define TRACE_CAP 131072u
bool rift_trace_enabled(const struct rift_scroll_stats *s) { return s && s->trace; }
void rift_trace(struct rift_scroll_stats *s, enum rift_trace_event e, uint32_t seq, uint64_t a, uint64_t b, uint64_t c) {
    if (!rift_trace_enabled(s)) return;
    if (s->used == TRACE_CAP) { ++s->lost; return; }
    s->trace[s->used++] = (struct record){now_ns(),a,b,c,e,seq};
}
static void needs(struct wl_listener *l, void *data) {
    (void)data;
    struct rift_scroll_stats *s=wl_container_of(l,s,needs);
    rift_trace(s,RIFT_T_NEEDS,0,0,0,0);
}
static void collect_timers(struct rift_scroll_stats *s) {
    for (unsigned i=0;i<4;i++) {
        struct timer_slot *p=&s->timers[i];
        if (!p->pending) continue;
        int n=wlr_render_timer_get_duration_ns(p->timer);
        if (n<0) continue;
        rift_trace(s,RIFT_T_GPU_DURATION,p->seq,(uint64_t)n,0,0);
        p->pending=false;
    }
}
struct wlr_render_timer *rift_trace_timer(struct rift_scroll_stats *s, struct wlr_renderer *r, uint32_t seq) {
    if (!rift_trace_enabled(s) || s->no_timer) return NULL;
    collect_timers(s);
    for (unsigned i=0;i<4;i++) {
        struct timer_slot *p=&s->timers[i];
        if (p->pending) continue;
        if (!p->timer && !(p->timer=wlr_render_timer_create(r))) { s->no_timer=true; return NULL; }
        p->seq=seq; p->pending=true; return p->timer;
    }
    return NULL; // outstanding queries must not delay the compositor
}
// Snapshot the *existing* implicit writer fence. Do not supply a signal
// timeline to wlroots: that could change normal implicit-sync semantics.
static void finish_watch(struct fence_watch *w) {
    if (w->source) wl_event_source_remove(w->source);
    close(w->fd);
    *w=(struct fence_watch){0};
}
static int fence_ready(int fd,uint32_t mask,void *data) {
    struct fence_watch *w=data;
    struct sync_file_info info={0};
    struct sync_fence_info details[8]={0};
    uint64_t last=0;
    bool ok=!(mask&WL_EVENT_ERROR) && ioctl(fd,SYNC_IOC_FILE_INFO,&info)==0 && info.status>0;
    if (ok && info.num_fences && info.num_fences<=8) {
        info.sync_fence_info=(uintptr_t)details;
        if (ioctl(fd,SYNC_IOC_FILE_INFO,&info)==0)
            for(unsigned i=0;i<info.num_fences && i<8;i++)
                if(details[i].status>0 && details[i].timestamp_ns>last) last=details[i].timestamp_ns;
    }
    // A readable sync_file is a buffer-ready observation, not an absolute
    // GPU timestamp. Already-signaled/stub fences may have no useful timestamp.
    rift_trace(w->s,RIFT_T_FENCE,w->seq,last,ok,0);
    finish_watch(w);return 0;
}
void rift_trace_fence(struct rift_scroll_stats *s, struct wlr_buffer *buf, uint32_t seq) {
    if (!rift_trace_enabled(s) || !buf) return;
    struct wlr_dmabuf_attributes attrs={0};
    if (!wlr_buffer_get_dmabuf(buf,&attrs) || attrs.n_planes<=0 ||
        attrs.n_planes>WLR_DMABUF_MAX_PLANES) { ++s->no_dmabuf; ++s->no_fence; return; }
    struct fence_watch *w=NULL;
    for (unsigned i=0;i<8;i++) if (!s->fences[i].s) { w=&s->fences[i]; break; }
    if (!w) { ++s->saturated_fence;return; }
    // Hardware modifiers may expose additional metadata planes. A readable
    // fence for plane 0 alone does not establish readiness of all planes.
    int fence=-1;
    for (int i=0;i<attrs.n_planes;i++) {
        bool duplicate=false;
        for(int j=0;j<i;j++) if(attrs.fd[i]==attrs.fd[j]) duplicate=true;
        if (duplicate) continue;
        struct dma_buf_export_sync_file ex={.flags=DMA_BUF_SYNC_READ,.fd=-1};
        if(ioctl(attrs.fd[i],DMA_BUF_IOCTL_EXPORT_SYNC_FILE,&ex)<0) goto unavailable;
        if(fence<0){fence=ex.fd;continue;}
        struct sync_merge_data merge={.name="rift-frame-trace",.fd2=ex.fd,.fence=-1};
        int rc=ioctl(fence,SYNC_IOC_MERGE,&merge);
        close(ex.fd);
        if(rc<0) goto unavailable;
        close(fence);fence=merge.fence;
    }
    w->fd=fence;w->seq=seq;w->s=s;
    w->source=wl_event_loop_add_fd(s->loop,w->fd,WL_EVENT_READABLE,fence_ready,w);
    if (!w->source) { ++s->no_fence;finish_watch(w); }
    return;
unavailable:
    ++s->no_fence; ++s->failed_export;
    if(fence>=0)close(fence);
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
    if (p->presented)
        rift_trace(s,RIFT_T_PRESENT,p->commit_seq,to_ns(p->when),p->seq,
                   ((uint64_t)p->flags<<32) | (uint32_t)(p->refresh>0 ? p->refresh : 0));
    else rift_trace(s,RIFT_T_DISCARD,p->commit_seq,0,0,0);
    if (!s->last_axis || now_ns()-s->last_axis>ACTIVE_NS) { s->prev_present=0;return; }
    if (!p->presented) { ++s->discarded;return; }
    uint64_t t=to_ns(p->when);
    if (s->prev_present && t>s->prev_present) count(&s->interval,t-s->prev_present);
    s->prev_present=t;
}
static void detach(struct wl_listener *l,void *data) {
    (void)data;
    struct rift_scroll_stats *s=wl_container_of(l,s,gone);
    if (s->trace) wl_list_remove(&s->needs.link);
    wl_list_remove(&s->present.link);wl_list_remove(&s->gone.link);s->gone.notify=NULL;
}
struct rift_scroll_stats *rift_scroll_stats_create(struct wlr_output *out, struct wl_event_loop *loop) {
    const char *v=getenv("RIFT_SCROLL_STATS");
    const char *trace=getenv("RIFT_FRAME_TRACE");
    bool detail=trace && !strcmp(trace,"1");
    if ((!v || strcmp(v,"1")) && !detail) return NULL;
    struct rift_scroll_stats *s=calloc(1,sizeof(*s));
    if (!s) return NULL;
    s->loop=loop;
    if (detail) {
        s->trace=calloc(TRACE_CAP,sizeof(*s->trace));
        if (s->trace) { s->needs.notify=needs; wl_signal_add(&out->events.needs_frame,&s->needs); }
        else fputs("rift: frame trace allocation unavailable\n",stderr);
    }
    s->present.notify=present;s->gone.notify=detach;
    wl_signal_add(&out->events.present,&s->present);wl_signal_add(&out->events.destroy,&s->gone);
    return s;
}
void rift_scroll_stats_axis(struct rift_scroll_stats *s) {
    rift_trace(s,RIFT_T_AXIS,0,0,0,0);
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
    if (s->trace) {
        for (unsigned i=0;i<8;i++) if (s->fences[i].s) finish_watch(&s->fences[i]);
        fprintf(stderr,"rift: trace fences unavailable=%"PRIu64" no_dmabuf=%"PRIu64
                " export_failed=%"PRIu64" saturated=%"PRIu64"\n",
                s->no_fence,s->no_dmabuf,s->failed_export,s->saturated_fence);
        collect_timers(s);
        static const char *names[]={"axis","request","frame","content","paint","submit","animation",
                                    "callbacks","present","discard","gpu_duration","needs","fence"};
        fprintf(stderr,"rift: frame_trace_v1 stored=%u dropped=%"PRIu64" gpu_timer=%s\n",
                s->used,s->lost,s->no_timer ? "unsupported" : "see_samples");
        for (unsigned i=0;i<s->used;i++) {
            const struct record *r=&s->trace[i];
            fprintf(stderr,"FT %"PRIu64" %s %u %"PRIu64" %"PRIu64" %"PRIu64"\n",
                    r->t,names[r->event],r->seq,r->a,r->b,r->c);
        }
        for (unsigned i=0;i<4;i++) if(s->timers[i].timer) wlr_render_timer_destroy(s->timers[i].timer);
        free(s->trace);
    }
    free(s);
}
