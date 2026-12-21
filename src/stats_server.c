#include "session_stats.h"
#include "drm_usage.h"
#include "rift-stats-server.h"
#include <wayland-server-core.h>
#include <stdio.h>
#include <limits.h>
#include <time.h>
#include <unistd.h>

static int read_pss_kib(void) {
    FILE *f=fopen("/proc/self/smaps_rollup","re");
    if (!f) return -1;
    char line[256]; long long kb; int result=-1;
    while (fgets(line,sizeof(line),f)) {
        if (sscanf(line,"Pss: %lld kB",&kb)==1 && kb>=0 && kb<=INT_MAX) { result=(int)kb; break; }
    }
    fclose(f); return result;
}
static void destroy(struct wl_client *c,struct wl_resource *r) { (void)c; wl_resource_destroy(r); }
static const struct rift_stats_v1_interface requests={.destroy=destroy};
static void bind_stats(struct wl_client *c,void *renderer,uint32_t ver,uint32_t id) {
    struct wl_resource *r=wl_resource_create(c,&rift_stats_v1_interface,ver,id);
    if (!r) { wl_client_post_no_memory(c); return; }
    wl_resource_set_implementation(r,&requests,NULL,NULL);
    uid_t uid;
    wl_client_get_credentials(c,NULL,&uid,NULL);
    const bool report_vram=ver>=RIFT_STATS_V1_VRAM_SINCE_VERSION;
    if (uid!=getuid()) {
        if (report_vram) rift_stats_v1_send_vram(r,0,0,0);
        rift_stats_v1_send_sample(r,-1,"unknown"); return;
    }
    // No idle sampling; bound work even under watch(1) or many requests.
    static int pss=-1;
    static uint64_t vram=0;
    static long long last_vram_ms=-1000;
    static bool has_vram=false;
    static long long last_ms=-1000;
    struct timespec ts; clock_gettime(CLOCK_MONOTONIC,&ts);
    long long ms=(long long)ts.tv_sec*1000+ts.tv_nsec/1000000;
    if (ms-last_ms>=1000) { pss=read_pss_kib(); last_ms=ms; }
    if (report_vram) {
        if (ms-last_vram_ms>=1000) { has_vram=rift_drm_vram_self(&vram); last_vram_ms=ms; }
        rift_stats_v1_send_vram(r,has_vram,has_vram ? (uint32_t)(vram>>32) : 0,
            has_vram ? (uint32_t)vram : 0);
    }
    rift_stats_v1_send_sample(r,pss,renderer);
}
bool rift_stats_init(struct wl_display *d,const char *renderer) {
    return wl_global_create(d,&rift_stats_v1_interface,2,(void*)renderer,bind_stats)!=NULL;
}
