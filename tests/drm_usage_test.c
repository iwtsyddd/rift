#define _GNU_SOURCE
#include "drm_usage.h"
#include <assert.h>
#include <string.h>

static struct rift_drm_usage example(const char *text) {
    struct rift_drm_usage r={0};
    FILE *f=fmemopen((void *)text,strlen(text),"r");
    assert(f && rift_drm_usage_parse(f,&r));
    fclose(f);
    return r;
}
int main(void) {
    const struct rift_drm_usage a=example("drm-driver:\tamdgpu\ndrm-pdev:\t0000:01:00.0\n"
        "drm-client-id:\t17\ndrm-total-vram: 900 MiB\ndrm-resident-vram: 12 MiB\n"
        "drm-memory-vram: 998 MiB\ndrm-shared-vram: 40 MiB\n");
    const struct rift_drm_usage b=example("drm-client-id: 17\ndrm-pdev: 0000:02:00.0\n"
        "drm-driver: amdgpu\ndrm-memory-vram: 1000 KiB\n");
    const struct rift_drm_usage c=example("drm-client-id: 18\ndrm-driver: other\n"
        "drm-memory-vram: 500 KiB\ndrm-total-vram: 160 KiB\n");
    const struct rift_drm_usage d=example("drm-client-id: 19\ndrm-resident-vram: 4096\n");
    const struct rift_drm_usage zero=example("drm-client-id: 20\ndrm-resident-vram: 0 KiB\n");
    assert(a.has_vram && a.vram_kib==12*1024 && c.has_vram==false && d.vram_kib==4);
    uint64_t kib;
    const struct rift_drm_usage records[]={a,a,b,c,d,zero};
    assert(rift_drm_usage_sum(records,sizeof(records)/sizeof(*records),&kib) && kib==12*1024+1004);
    assert(!rift_drm_usage_sum(&c,1,&kib));
    assert(rift_drm_usage_sum(&zero,1,&kib) && !kib);
    const struct rift_drm_usage overflow[]={ {.id=200,.vram_kib=UINT64_MAX,.has_vram=true}, d };
    assert(!rift_drm_usage_sum(overflow,2,&kib));
    return 0;
}
