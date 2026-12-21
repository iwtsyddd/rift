/* Private headless test only. Observe output feedback on both binaries,
 * including baselines without FT support. No connection to a VT or KMS node. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <fcntl.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <wlr/backend/headless.h>
#include <wlr/types/wlr_output.h>
#include <wlr/render/allocator.h>

static struct wl_listener on_present, on_destroy;
struct sample { uint64_t ns; uint32_t seq, flags; };
static struct sample samples[65536];
static unsigned n, lost;
static int render_fd=-1;
static bool attached;

static void destroy(struct wl_listener *l,void *unused) {
    (void)l;(void)unused;
    attached=false;
    wl_list_remove(&on_present.link);
    wl_list_remove(&on_destroy.link);
}
static void present(struct wl_listener *l,void *data) {
    (void)l;
    const struct wlr_output_event_present *p=data;
    if (!p->presented) return;
    if (n==sizeof(samples)/sizeof(*samples)) { ++lost;return; }
    samples[n++]=(struct sample){p->when.tv_sec*UINT64_C(1000000000)+p->when.tv_nsec,p->seq,p->flags};
}
bool wlr_output_init_render(struct wlr_output *out,struct wlr_allocator *allocator,
        struct wlr_renderer *renderer) {
    bool (*real)(struct wlr_output *,struct wlr_allocator *,struct wlr_renderer *) =
        dlsym(RTLD_NEXT,"wlr_output_init_render");
    if (!real) abort();
    if (!real(out,allocator,renderer)) return false;
    if (attached) abort(); // This observer is deliberately single-output.
    attached=true;
    on_destroy.notify=destroy; on_present.notify=present;
    wl_signal_add(&out->events.destroy,&on_destroy);
    wl_signal_add(&out->events.present,&on_present);
    return true;
}
int wlr_backend_get_drm_fd(struct wlr_backend *backend) {
    int (*real)(struct wlr_backend *)=dlsym(RTLD_NEXT,"wlr_backend_get_drm_fd");
    if (!real) abort();
    int fd=real(backend);
    const char *path=getenv("RIFT_QA_HEADLESS_RENDER_NODE");
    if (fd>=0 || !path || !wlr_backend_is_headless(backend)) return fd;
    unsigned i;char extra,expected[48];
    if (sscanf(path,"/dev/dri/renderD%u%c",&i,&extra)!=1 || i<128 || i>255) abort();
    snprintf(expected,sizeof(expected),"/dev/dri/renderD%u",i);
    if (strcmp(expected,path)) abort();
    if (render_fd<0) render_fd=open(path,O_RDWR|O_CLOEXEC|O_NOFOLLOW);
    return render_fd;
}
__attribute__((constructor)) static void private_compositor_only(void) { unsetenv("LD_PRELOAD"); }
__attribute__((destructor)) static void report(void) {
    fprintf(stderr,"QA pacing observed=%u lost=%u\n",n,lost);
    for (unsigned i=0;i<n;i++)
        fprintf(stderr,"QAP %llu %u %u\n",(unsigned long long)samples[i].ns,samples[i].seq,samples[i].flags);
    if(render_fd>=0)close(render_fd);
}
