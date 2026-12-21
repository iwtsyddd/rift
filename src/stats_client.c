#define _GNU_SOURCE
#include "session_stats.h"
#include "rift-stats-client.h"
#include <wayland-client.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <poll.h>
#include <time.h>
#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

struct query {
    struct rift_stats_v1 *stats;
    bool done, has_vram;
    int pss; const char *renderer;
    uint64_t vram_kib;
};
static void vram(void *data,struct rift_stats_v1 *o,uint32_t available,uint32_t hi,uint32_t lo) {
    (void)o;
    struct query *q=data;
    q->has_vram=available==1;
    q->vram_kib=((uint64_t)hi<<32)|lo;
}
static void sample(void *data,struct rift_stats_v1 *o,int32_t pss,const char *renderer) {
    (void)o;
    struct query *q=data;
    q->pss=pss;
    q->renderer=strcmp(renderer,"vulkan")==0?"vulkan":strcmp(renderer,"pixman")==0?"pixman":"unknown";
    q->done=true;
}
static const struct rift_stats_v1_listener listener={.sample=sample,.vram=vram};
static void added(void *data,struct wl_registry *r,uint32_t name,const char *iface,uint32_t version) {
    struct query *q=data;
    if (!q->stats && version>=1 && strcmp(iface,rift_stats_v1_interface.name)==0) {
        q->stats=wl_registry_bind(r,name,&rift_stats_v1_interface,version>=2?2:1);
        if (q->stats) rift_stats_v1_add_listener(q->stats,&listener,q);
    }
}
static void removed(void *data,struct wl_registry *r,uint32_t name) { (void)data;(void)r;(void)name; }
static const struct wl_registry_listener reg_listener={.global=added,.global_remove=removed};
static long long now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC,&t); return (long long)t.tv_sec*1000+t.tv_nsec/1000000; }

int rift_stats_query(void) {
    const char *name=getenv("WAYLAND_DISPLAY"), *runtime=getenv("XDG_RUNTIME_DIR");
    struct sockaddr_un addr={.sun_family=AF_UNIX};
    int n=-1;
    if (name && *name=='/') n=snprintf(addr.sun_path,sizeof(addr.sun_path),"%s",name);
    else if (runtime && *runtime=='/' && name && !strchr(name,'/'))
        n=snprintf(addr.sun_path,sizeof(addr.sun_path),"%s/%s",runtime,name);
    if (n<0 || (size_t)n>=sizeof(addr.sun_path)) goto unavailable;
    int fd=socket(AF_UNIX,SOCK_STREAM|SOCK_NONBLOCK|SOCK_CLOEXEC,0);
    if (fd<0) goto unavailable;
    struct ucred peer={0}; socklen_t len=sizeof(peer);
    if (connect(fd,(struct sockaddr*)&addr,sizeof(addr)) || getsockopt(fd,SOL_SOCKET,SO_PEERCRED,&peer,&len) ||
        len!=sizeof(peer) || peer.uid!=getuid() || peer.pid<=0) { close(fd); goto unavailable; }
    char expected[64]; snprintf(expected,sizeof(expected),"rift-%ld",(long)peer.pid);
    if (strcmp(strrchr(addr.sun_path,'/')+1,expected)) { close(fd); goto unavailable; }
    // This connected socket pins peer identity even if the pathname or PID is reused.
    struct wl_display *d=wl_display_connect_to_fd(fd);
    if (!d) goto unavailable;
    struct query q={.pss=-1}; struct wl_registry *r=wl_display_get_registry(d);
    if (!r) { wl_display_disconnect(d); goto unavailable; }
    wl_registry_add_listener(r,&reg_listener,&q);
    long long until=now()+2000;
    while (!q.done) {
        if (wl_display_dispatch_pending(d)<0 || q.done) break;
        short events=POLLIN;
        if (wl_display_flush(d)<0) { if (errno!=EAGAIN) break; events|=POLLOUT; }
        int remaining=(int)(until-now()); if (remaining<=0) break;
        struct pollfd p={fd,events,0};
        int ret=poll(&p,1,remaining);
        if (ret<0 && errno==EINTR) continue;
        if (ret<=0 || p.revents&(POLLERR|POLLNVAL|POLLHUP)) break;
        if ((p.revents&POLLIN) && wl_display_dispatch(d)<0) break;
    }
    if (q.stats) rift_stats_v1_destroy(q.stats);
    wl_registry_destroy(r); wl_display_disconnect(d);
    if (!q.done) goto unavailable;
    printf("Rift PID %ld | renderer %s | ",(long)peer.pid,q.renderer);
    if (q.pss<0) printf("PSS unavailable");
    else printf("PSS %.2f MiB (%d KiB)",q.pss/1024.,q.pss);
    if (q.has_vram) printf(" | VRAM resident (DRM) %.2f MiB (%"PRIu64" KiB)\n",q.vram_kib/1024.,q.vram_kib);
    else puts(" | VRAM resident (DRM) unavailable");
    return q.pss<0 && !q.has_vram;
unavailable:
    fputs("rift: no responding Rift stats API on this WAYLAND_DISPLAY\n",stderr); return 1;
}
