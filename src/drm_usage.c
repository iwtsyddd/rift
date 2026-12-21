#define _GNU_SOURCE
#include "drm_usage.h"
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <unistd.h>

static bool number(const char *text,uint64_t *value,const char **rest) {
    while (isspace((unsigned char)*text)) ++text;
    if (!isdigit((unsigned char)*text)) return false;
    errno=0;
    char *end;
    unsigned long long parsed=strtoull(text,&end,10);
    if (errno) return false;
    while (isspace((unsigned char)*end)) ++end;
    *value=parsed;
    *rest=end;
    return true;
}
static bool memory(const char *text,uint64_t *kib) {
    uint64_t n;
    const char *unit;
    if (!number(text,&n,&unit)) return false;
    if (!strcmp(unit,"KiB")) { *kib=n; return true; }
    if (!strcmp(unit,"MiB") && n<=UINT64_MAX/1024) { *kib=n*1024; return true; }
    if (!*unit) { *kib=n/1024; return true; } // no suffix means bytes
    return false;
}
bool rift_drm_usage_parse(FILE *f,struct rift_drm_usage *out) {
    struct rift_drm_usage result={0};
    char line[256], driver[32]={0};
    bool id=false,resident=false,legacy=false;
    uint64_t old_kib=0;
    while (fgets(line,sizeof(line),f)) {
        char *sep=strchr(line,':');
        if (!sep) continue;
        *sep++='\0';
        if (!strcmp(line,"drm-client-id")) {
            const char *end;
            id=number(sep,&result.id,&end) && !*end;
        } else if (!strcmp(line,"drm-pdev")) {
            if (sscanf(sep,"%31s",result.device)!=1) return false;
        } else if (!strcmp(line,"drm-driver")) {
            if (sscanf(sep,"%31s",driver)!=1) return false;
        } else if (!strcmp(line,"drm-resident-vram") || !strcmp(line,"drm-memory-vram")) {
            char *end=sep+strlen(sep);
            while (end>sep && isspace((unsigned char)end[-1])) *--end='\0';
            if (!strcmp(line,"drm-resident-vram")) resident=memory(sep,&result.vram_kib);
            else legacy=memory(sep,&old_kib);
        }
    }
    if (!id) return false;
    result.has_vram=resident || (legacy && !strcmp(driver,"amdgpu"));
    if (!resident && result.has_vram) result.vram_kib=old_kib;
    *out=result;
    return true;
}
bool rift_drm_usage_sum(const struct rift_drm_usage *entries,size_t count,uint64_t *kib) {
    bool found=false;
    *kib=0;
    for (size_t i=0;i<count;++i) {
        const struct rift_drm_usage *e=&entries[i];
        if (!e->has_vram) continue;
        // Descriptor clones refer to the same drm_file. The sample can
        // change during a scan; keep the first valid measurement for it.
        bool duplicate=false;
        for (size_t j=0;j<i;++j)
            if (entries[j].has_vram && e->id==entries[j].id && !strcmp(e->device,entries[j].device))
                { duplicate=true; break; }
        if (duplicate) continue;
        if (*kib>UINT64_MAX-e->vram_kib) return false;
        found=true;
        *kib+=e->vram_kib;
    }
    return found;
}
bool rift_drm_vram_self(uint64_t *kib) {
    DIR *dir=opendir("/proc/self/fdinfo");
    if (!dir) return false;
    struct rift_drm_usage *items=NULL;
    size_t count=0,cap=0;
    bool ok=true;
    for (struct dirent *entry;(entry=readdir(dir));) {
        uint64_t n; const char *end;
        if (!number(entry->d_name,&n,&end) || *end || n>INT_MAX) continue;
        struct stat st;
        if (fstat((int)n,&st) || !S_ISCHR(st.st_mode) || major(st.st_rdev)!=226) continue; // Linux DRM
        int fd=openat(dirfd(dir),entry->d_name,O_RDONLY|O_CLOEXEC);
        if (fd<0) continue;
        FILE *f=fdopen(fd,"r");
        if (!f) { close(fd); ok=false; break; }
        struct rift_drm_usage item;
        bool valid=rift_drm_usage_parse(f,&item);
        fclose(f);
        if (!valid || !item.has_vram) continue;
        if (count==cap) {
            cap=cap?cap*2:8;
            struct rift_drm_usage *next=reallocarray(items,cap,sizeof(*items));
            if (!next) { ok=false; break; }
            items=next;
        }
        items[count++]=item;
    }
    closedir(dir);
    bool available=ok && rift_drm_usage_sum(items,count,kib);
    free(items);
    return available;
}
