#define _GNU_SOURCE
// User-initiated only. No screencopy global, parent connection or filesystem path.
#include "screenshot.h"
#include "output.h"
#include <cairo.h>
#include <drm_fourcc.h>
#include <errno.h>
#include <math.h>
#include <wlr/render/pass.h>
#include <wlr/render/wlr_texture.h>
#include <wlr/types/wlr_scene.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/eventfd.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <wlr/render/drm_syncobj.h>
#include <wlr/render/pixman.h>
#include <wlr/render/wlr_renderer.h>
#include <wlr/types/wlr_buffer.h>
#include <wlr/types/wlr_data_device.h>
#include <wlr/types/wlr_output.h>
#ifdef RIFT_SHOT_GBM
#include <gbm.h>
#endif

#define PIXEL_LIMIT (16u * 1024u * 1024u)
#define PNG_LIMIT (PIXEL_LIMIT * 4u + 1024u * 1024u)
#define IO_TIMEOUT_MS 5000
#define TRANSFER_LIMIT (96u * 1024u * 1024u)

struct png_image { atomic_uint refs; int fd; size_t len; };
static struct png_image *png_ref(struct png_image *png) {
    atomic_fetch_add(&png->refs,1);
    return png;
}
static void png_unref(struct png_image *png) {
    if (png && atomic_fetch_sub(&png->refs,1)==1) {
        close(png->fd); free(png);
    }
}
static void *pixels_alloc(size_t len) {
    // Malloc can raise its dynamic mmap threshold after a large free and
    // retain the next 4K scratch block in the heap. This storage is always
    // returned to the kernel at the end of the job.
    void *p=mmap(NULL,len,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
    return p==MAP_FAILED ? NULL : p;
}

static int64_t monotonic_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}
static bool ready_fd(int fd, short events, int64_t end) {
    struct pollfd p = {.fd = fd, .events = events};
    for (;;) {
        int64_t left = end - monotonic_ms();
        if (left <= 0) return false;
        int n = poll(&p, 1, (int)left);
        if (n >= 0) return n && (p.revents & events) && !(p.revents & (POLLERR|POLLNVAL));
        if (errno != EINTR) return false;
    }
}
// Keep serving already accepted transfers when the clipboard is replaced.
// Every transfer owns its bytes/FD and has an absolute timeout; never block
// the Wayland thread on a client that isn't reading.
static atomic_uint transfers;
static atomic_size_t transfer_bytes;
// One seat, one worker. Output replacement can cancel publication before
// its worker has freed scratch buffers, but must not start another encoder.
static atomic_bool encoder_busy;
struct transfer { struct png_image *png; int fd; };
static void *send_png(void *arg) {
    struct transfer *t = arg;
    sigset_t set;
    sigemptyset(&set); sigaddset(&set,SIGPIPE);
    if (!pthread_sigmask(SIG_BLOCK,&set,NULL)) {
        const struct png_image *png=t->png;
        uint8_t buf[65536];
        size_t pos=0, size=0, sent=0;
        const int64_t end=monotonic_ms()+IO_TIMEOUT_MS;
        while (pos<png->len && ready_fd(t->fd,POLLOUT,end)) {
            if (sent==size) {
                size_t room=png->len-pos;
                ssize_t n=pread(png->fd,buf,room<sizeof(buf)?room:sizeof(buf),(off_t)pos);
                if (n<0 && errno==EINTR) continue;
                if (n<=0) break;
                size=n; sent=0;
            }
            ssize_t n=write(t->fd,buf+sent,size-sent);
            if (n<0 && (errno==EAGAIN || errno==EINTR)) continue;
            if (n<=0) break;
            sent+=n; pos+=n;
        }
    }
    const size_t charged=t->png->len;
    close(t->fd); png_unref(t->png); free(t);
    atomic_fetch_sub(&transfer_bytes,charged);
    atomic_fetch_sub(&transfers,1);
    return NULL;
}
struct png_source { struct wlr_data_source base; struct png_image *png; };
static void offer_send(struct wlr_data_source *src, const char *mime, int32_t fd) {
    struct png_source *s = wl_container_of(src,s,base);
    struct stat st;
    if (strcmp(mime,"image/png") || fstat(fd,&st) || !(S_ISFIFO(st.st_mode) || S_ISSOCK(st.st_mode) || S_ISREG(st.st_mode)))
        goto reject;
    int flags = fcntl(fd,F_GETFL);
    if (flags < 0 || fcntl(fd,F_SETFL,flags|O_NONBLOCK) < 0) goto reject;
    if (atomic_fetch_add(&transfers,1)<3) {
        const size_t charge=s->png->len;
        if (atomic_fetch_add(&transfer_bytes,charge)<=TRANSFER_LIMIT-charge) {
            struct transfer *t=malloc(sizeof(*t));
            if (t) {
                *t=(struct transfer){png_ref(s->png),fd};
                pthread_t thread;
                if (!pthread_create(&thread,NULL,send_png,t)) { pthread_detach(thread); return; }
                png_unref(t->png); free(t);
            }
        }
        atomic_fetch_sub(&transfer_bytes,charge);
    }
    atomic_fetch_sub(&transfers,1);
reject:
    close(fd);
}
static void offer_destroy(struct wlr_data_source *src) {
    struct png_source *s = wl_container_of(src,s,base);
    png_unref(s->png); free(s);
}
static const struct wlr_data_source_impl source_impl = {.send=offer_send,.destroy=offer_destroy};
static bool publish(struct wl_display *d, struct wlr_seat *seat, struct png_image *png) {
    struct png_source *s = calloc(1,sizeof(*s));
    if (!s) return false;
    s->png=png_ref(png);
    wlr_data_source_init(&s->base,&source_impl);
    char **slot = wl_array_add(&s->base.mime_types,sizeof(char *));
    if (!slot || !(*slot = strdup("image/png"))) { wlr_data_source_destroy(&s->base); return false; }
    wlr_seat_set_selection(seat,&s->base,wl_display_next_serial(d));
    return true;
}

struct job {
    atomic_uint refs;
    atomic_bool done;
    int x, y, width, height, event, fence, drm;
    uint32_t format;
    size_t stride;
    void *pixels; // packed CPU copy (Pixman); for Vulkan the worker maps the DMA-BUF
    struct wlr_dmabuf_attributes dma;
    struct png_image *png;
};
static void job_unref(struct job *j) {
    if (atomic_fetch_sub(&j->refs,1) != 1) return;
    if (j->event >= 0) close(j->event);
    if (j->drm >= 0) close(j->drm);
    if (j->fence >= 0) close(j->fence);
    wlr_dmabuf_attributes_finish(&j->dma);
    if (j->pixels) munmap(j->pixels,j->stride*j->height);
    png_unref(j->png);
    free(j);
}
struct blob { int fd; size_t len; };
static cairo_status_t append(void *arg, const unsigned char *data,unsigned len) {
    struct blob *b=arg;
    if (len>PNG_LIMIT-b->len) return CAIRO_STATUS_WRITE_ERROR;
    while (len) {
        ssize_t n=write(b->fd,data,len);
        if (n<0 && errno==EINTR) continue;
        if (n<=0) return CAIRO_STATUS_WRITE_ERROR;
        b->len+=n; data+=n; len-=n;
    }
    return CAIRO_STATUS_SUCCESS;
}
static bool bgr(uint32_t f) { return f == DRM_FORMAT_XBGR8888 || f == DRM_FORMAT_ABGR8888; }
static bool supported(uint32_t f) {
    return f == DRM_FORMAT_XRGB8888 || f == DRM_FORMAT_ARGB8888 || bgr(f);
}
static struct png_image *encode(struct job *j, const void *pixels, size_t stride) {
    size_t row = (size_t)j->width * 4;
    if (!pixels || !supported(j->format) || stride < row || stride > INT32_MAX) return NULL;
    // Cairo consumes native-endian RGB24 (the high byte is ignored). Convert
    // ABGR and unaligned strides without ever modifying the scanout buffer.
    uint8_t *copy = NULL;
    if (bgr(j->format) || stride%4 || (uintptr_t)pixels%4) {
        copy = pixels_alloc(row*j->height);
        if (!copy) return NULL;
        for (int y=0;y<j->height;y++) {
            const uint8_t *src = (const uint8_t *)pixels + y*stride;
            uint32_t *dst = (uint32_t *)(copy+y*row);
            if (!bgr(j->format)) { memcpy(dst,src,row); continue; }
            for (int x=0;x<j->width;x++) {
                uint32_t v; memcpy(&v,src+x*4,4);
                dst[x] = ((v & 255) << 16) | (v & 0x00ff00) | ((v >> 16) & 255);
            }
        }
        pixels = copy; stride = row;
    }
    struct blob b={.fd=memfd_create("rift-clipboard-png",MFD_CLOEXEC|MFD_ALLOW_SEALING)};
    cairo_status_t status=CAIRO_STATUS_WRITE_ERROR;
    if (b.fd>=0) {
        cairo_surface_t *image=cairo_image_surface_create_for_data((unsigned char *)pixels,
            CAIRO_FORMAT_RGB24,j->width,j->height,(int)stride);
        status=cairo_surface_write_to_png_stream(image,append,&b);
        cairo_surface_destroy(image);
    }
    if (copy) munmap(copy,row*j->height);
    // Keep one immutable anonymous payload for the selection. Receivers
    // take independent references and cursors; replaces never mutate it.
    struct png_image *png=NULL;
    if (status==CAIRO_STATUS_SUCCESS && b.len &&
        fcntl(b.fd,F_ADD_SEALS,F_SEAL_SHRINK|F_SEAL_GROW|F_SEAL_WRITE|F_SEAL_SEAL)==0)
        png=malloc(sizeof(*png));
    if (!png) { if (b.fd>=0) close(b.fd);return NULL; }
    atomic_init(&png->refs,1);
    png->fd=b.fd; png->len=b.len;
    return png;
}
#ifdef RIFT_SHOT_GBM
// Import the real scanout modifier on a separate GBM device. gbm_bo_map
// detiles when necessary. Only the worker touches this device/BO or waits for
// the GPU: no waiting for scanout or CPU readback in the compositor loop.
static struct png_image *encode_dma(struct job *j) {
    struct wlr_dmabuf_attributes *a = &j->dma;
    int64_t end = monotonic_ms() + IO_TIMEOUT_MS;
    if (j->fence >= 0) {
        if (!ready_fd(j->fence,POLLIN,end)) return NULL;
    } else for (int i=0;i<a->n_planes;i++)
        if (!ready_fd(a->fd[i],POLLIN,end)) return NULL;
    struct gbm_device *dev = gbm_create_device(j->drm);
    if (!dev) return NULL;
    struct gbm_bo *bo = NULL;
    if (a->modifier == DRM_FORMAT_MOD_INVALID && a->n_planes==1 && !a->offset[0]) {
        struct gbm_import_fd_data info = { .fd=a->fd[0],.width=a->width,.height=a->height,.stride=a->stride[0],.format=a->format };
        bo = gbm_bo_import(dev,GBM_BO_IMPORT_FD,&info,0);
    } else {
        struct gbm_import_fd_modifier_data info = {.width=a->width,.height=a->height,.format=a->format,
            .modifier=a->modifier,.num_fds=(unsigned)a->n_planes};
        for (int i=0;i<a->n_planes;i++) {
            info.fds[i]=a->fd[i]; info.strides[i]=a->stride[i]; info.offsets[i]=a->offset[i];
        }
        bo = gbm_bo_import(dev,GBM_BO_IMPORT_FD_MODIFIER,&info,0);
    }
    struct png_image *png = NULL;
    if (bo) {
        uint32_t stride=0; void *cookie=NULL;
        void *ptr=gbm_bo_map(bo,j->x,j->y,j->width,j->height,GBM_BO_TRANSFER_READ,&stride,&cookie);
        if (ptr) { png=encode(j,ptr,stride); gbm_bo_unmap(bo,cookie); }
        gbm_bo_destroy(bo);
    }
    gbm_device_destroy(dev);
    return png;
}
#endif
static void *encode_worker(void *arg) {
    struct job *j = arg;
    if (j->pixels) j->png=encode(j,j->pixels,j->stride);
#ifdef RIFT_SHOT_GBM
    else j->png=encode_dma(j);
#endif
    atomic_store_explicit(&j->done,true,memory_order_release);
    uint64_t one=1;
    while (write(j->event,&one,sizeof(one)) < 0 && errno == EINTR) {}
    job_unref(j);
    atomic_store(&encoder_busy,false);
    return NULL;
}

struct rift_screenshot {
    struct wl_display *display;
    struct wlr_seat *seat;
    struct wl_listener changed;
    bool superseded;
    bool cursor_locked, region, selecting, dragging, moved;
    struct wlr_texture *preview;
    struct wlr_buffer *snapshot;
    int x0,y0,x1,y1,ow,oh,mx,my;
    uint32_t accent;
    struct wl_event_source *event;
    struct wlr_buffer *hold;
    struct job *job;
};
void rift_shot_finish(struct rift_output *g) {
    struct rift_screenshot *s=g->shot;
    if (!s) return;
    g->shot=NULL;
    wl_list_remove(&s->changed.link);
    if (s->cursor_locked && g->output) wlr_output_lock_software_cursors(g->output,false);
    if (s->preview) wlr_texture_destroy(s->preview);
    if (s->snapshot) wlr_buffer_drop(s->snapshot);
    if (s->event) wl_event_source_remove(s->event);
    if (s->hold) wlr_buffer_unlock(s->hold);
    if (s->job) job_unref(s->job);
    free(s);
}
void rift_shot_cancel_pending(struct rift_output *g) {
    // Don't photograph a different frame after a VT switch or host focus
    // change. An already captured frame may finish encoding normally.
    if (g->shot && !g->shot->job) {
        bool redraw = g->shot->region;
        rift_shot_finish(g);
        if (redraw) rift_damage_all(g);
    }
}
static int completed(int fd,uint32_t mask,void *arg) {
    (void)fd; (void)mask;
    struct rift_output *g=arg;
    struct rift_screenshot *s=g->shot;
    if (!atomic_load_explicit(&s->job->done,memory_order_acquire)) return 0;
    // Never overwrite something explicitly copied while PNG encoding ran.
    if (!s->job->png) fputs("rift: unable to read or encode screenshot\n",stderr);
    else if (!s->superseded && !publish(s->display,s->seat,s->job->png))
        fputs("rift: unable to offer screenshot\n",stderr);
    rift_shot_finish(g);
    return 0;
}
static void selection_changed(struct wl_listener *listener,void *data) {
    (void)data;
    struct rift_screenshot *s=wl_container_of(listener,s,changed);
    s->superseded=true;
}
static void request(struct rift_output *g,struct wl_display *d,struct wlr_seat *seat,bool region,uint32_t accent) {
    if (g->shot || atomic_load(&encoder_busy) || !g->output || !g->viewport) return;
    struct rift_screenshot *s=calloc(1,sizeof(*s));
    if (!s) return;
    g->shot=s; s->display=d; s->seat=seat; s->changed.notify=selection_changed;
    wl_signal_add(&seat->events.set_selection,&s->changed);
    // Include the pointer on both hardware-cursor and software-cursor outputs.
    s->selecting=s->region=region; s->accent=accent;
    rift_output_size(g,&s->ow,&s->oh);
    if (region) {
        if (s->ow<=0 || s->oh<=0 || (uint64_t)s->ow*s->oh>PIXEL_LIMIT ||
            g->output->scale!=1 || g->output->transform!=WL_OUTPUT_TRANSFORM_NORMAL ||
            !(s->snapshot=rift_shot_snapshot(g,s->ow,s->oh)) ||
            !(s->preview=wlr_texture_from_buffer(g->renderer,s->snapshot))) {
            fputs("rift: unable to freeze screenshot; clipboard unchanged\n",stderr);
            rift_shot_finish(g);
            return;
        }
    }
    s->cursor_locked=true;
    wlr_output_lock_software_cursors(g->output,true);
    rift_damage_all(g);
}
void rift_shot_request(struct rift_output *g,struct wl_display *d,struct wlr_seat *seat) {
    request(g,d,seat,false,0);
}
void rift_shot_begin_region(struct rift_output *g,struct wl_display *d,struct wlr_seat *seat,uint32_t accent) {
    request(g,d,seat,true,accent);
}
bool rift_shot_selecting(const struct rift_output *g) { return g->shot && g->shot->selecting; }
bool rift_shot_hide_cursor(const struct rift_output *g) {
    return rift_shot_selecting(g);
}
// Both drag endpoints denote pixels. Thus the last row/column and 1px-wide
// slivers remain reachable even on native devices clamped just below width.
static int coord(double x,int size) {
    return (int)fmax(0,fmin(size-1,floor(x)));
}
static struct wlr_box crop(const struct rift_screenshot *s) {
    return (struct wlr_box){s->x0<s->x1?s->x0:s->x1,s->y0<s->y1?s->y0:s->y1,
                            abs(s->x1-s->x0)+1,abs(s->y1-s->y0)+1};
}
void rift_shot_motion(struct rift_output *g,double x,double y) {
    struct rift_screenshot *s=g->shot;
    if (!s || !s->selecting) return;
    int nx=coord(x,s->ow),ny=coord(y,s->oh);
    if (nx==s->mx && ny==s->my) return;
    struct wlr_box old_pointer={s->mx-11,s->my-11,23,23},new_pointer={nx-11,ny-11,23,23};
    wlr_damage_ring_add_box(&g->viewport->damage_ring,&old_pointer);
    wlr_damage_ring_add_box(&g->viewport->damage_ring,&new_pointer);
    s->mx=nx; s->my=ny;
    if (!s->dragging) { rift_schedule_frame(g); return; }
    struct wlr_box old=crop(s);
    s->x1=nx; s->y1=ny;
    if (s->x1!=s->x0 || s->y1!=s->y0) s->moved=true;
    struct wlr_box cur=crop(s);
    wlr_damage_ring_add_box(&g->viewport->damage_ring,&old);
    wlr_damage_ring_add_box(&g->viewport->damage_ring,&cur);
    rift_schedule_frame(g);
}
static void capture(struct rift_output *g,struct wlr_buffer *buf,
                    struct wlr_drm_syncobj_timeline *timeline,uint64_t point);
void rift_shot_button(struct rift_output *g,double x,double y,bool down) {
    struct rift_screenshot *s=g->shot;
    if (!s || !s->selecting) return;
    if (down && !s->dragging) {
        s->dragging=true;
        s->x0=s->x1=coord(x,s->ow); s->y0=s->y1=coord(y,s->oh);
        rift_damage_all(g);
    } else if (!down && s->dragging) {
        rift_shot_motion(g,x,y);
        if (!s->moved) { rift_shot_cancel_pending(g); return; }
        s->selecting=false;
        // Hide the modal immediately. Encode only the crop from the same
        // immutable buffer, never from a later output frame.
        wlr_texture_destroy(s->preview); s->preview=NULL;
        rift_damage_all(g);
        capture(g,s->snapshot,NULL,0);
    }
}
static void rect(struct wlr_render_pass *pass,pixman_region32_t *damage,struct wlr_render_color c,
                 int x,int y,int w,int h) {
    if (w>0 && h>0) wlr_render_pass_add_rect(pass,&(struct wlr_render_rect_options){
        .box={x,y,w,h},.clip=damage,.color=c});
}
bool rift_shot_paint(struct rift_output *g,struct wlr_render_pass *pass,pixman_region32_t *damage) {
    const struct rift_screenshot *s=g->shot;
    if (!s || !s->selecting) return false;
    wlr_render_pass_add_texture(pass,&(struct wlr_render_texture_options){
        .texture=s->preview,.clip=damage,.dst_box={0,0,s->ow,s->oh},
        .filter_mode=WLR_SCALE_FILTER_NEAREST,.blend_mode=WLR_RENDER_BLEND_MODE_NONE});
    struct wlr_render_color shade={0,0,0,.42f};
    if (!s->dragging) {
        rect(pass,damage,shade,0,0,s->ow,s->oh);
        struct wlr_render_color ink={1,1,1,1};
        rect(pass,damage,ink,s->mx-10,s->my,7,1);
        rect(pass,damage,ink,s->mx+4,s->my,7,1);
        rect(pass,damage,ink,s->mx,s->my-10,1,7);
        rect(pass,damage,ink,s->mx,s->my+4,1,7);
        return true;
    }
    struct wlr_box b=crop(s);
    rect(pass,damage,shade,0,0,s->ow,b.y);
    rect(pass,damage,shade,0,b.y+b.height,s->ow,s->oh-b.y-b.height);
    rect(pass,damage,shade,0,b.y,b.x,b.height);
    rect(pass,damage,shade,b.x+b.width,b.y,s->ow-b.x-b.width,b.height);
    uint32_t a=s->accent;
    struct wlr_render_color edge={(a>>24)/255.f,((a>>16)&255)/255.f,((a>>8)&255)/255.f,1};
    rect(pass,damage,edge,b.x,b.y,b.width,1);
    rect(pass,damage,edge,b.x,b.y+b.height-1,b.width,1);
    rect(pass,damage,edge,b.x,b.y,1,b.height);
    rect(pass,damage,edge,b.x+b.width-1,b.y,1,b.height);
    return true;
}
void rift_shot_frame(struct rift_output *g,const struct wlr_output_state *st) {
    struct rift_screenshot *s=g->shot;
    if (s->job || s->region) return;
    capture(g,st ? st->buffer : NULL,st ? st->wait_timeline : NULL,st ? st->wait_point : 0);
}
static void capture(struct rift_output *g,struct wlr_buffer *buf,
                    struct wlr_drm_syncobj_timeline *timeline,uint64_t point) {
    struct rift_screenshot *s=g->shot;
    if (!buf || buf->width<=0 || buf->height<=0 ||
        (uint64_t)buf->width*buf->height>PIXEL_LIMIT) goto fail;
    struct job *j=calloc(1,sizeof(*j));
    if (!j) goto fail;
    s->job=j; atomic_init(&j->refs,1); atomic_init(&j->done,false);
    j->event=j->drm=j->fence=-1; j->width=buf->width; j->height=buf->height;
    if (s->region) {
        // Rift's current output contract is untransformed scale 1. Reject a
        // mode change rather than publishing a differently mapped rectangle.
        if (s->ow != buf->width || s->oh != buf->height ||
            g->output->transform != WL_OUTPUT_TRANSFORM_NORMAL || g->output->scale != 1) goto fail;
        struct wlr_box box=crop(s);
        j->x=box.x; j->y=box.y; j->width=box.width; j->height=box.height;
    }
    if (wlr_renderer_is_pixman(g->renderer)) {
        void *map; size_t stride;
        if (!wlr_buffer_begin_data_ptr_access(buf,WLR_BUFFER_DATA_PTR_ACCESS_READ,&map,&j->format,&stride)) goto fail;
        j->stride=(size_t)j->width*4;
        if (supported(j->format) && stride>=(size_t)buf->width*4 && (j->pixels=pixels_alloc(j->stride*j->height))) {
            for (int y=0;y<j->height;y++) memcpy((char *)j->pixels+y*j->stride,(char *)map+(j->y+y)*stride+(size_t)j->x*4,j->stride);
        }
        wlr_buffer_end_data_ptr_access(buf);
        if (!j->pixels) goto fail;
    } else {
#ifdef RIFT_SHOT_GBM
        struct wlr_dmabuf_attributes a;
        if (!wlr_buffer_get_dmabuf(buf,&a) || a.width!=buf->width || a.height!=buf->height || !supported(a.format) || a.n_planes<1 ||
            a.n_planes>WLR_DMABUF_MAX_PLANES) goto fail;
        // Only record FDs we own, also when a dup fails partway through.
        j->dma=a; j->dma.n_planes=0;
        for (int i=0;i<a.n_planes;i++) {
            int fd=fcntl(a.fd[i],F_DUPFD_CLOEXEC,0);
            if (fd<0) goto fail;
            j->dma.fd[j->dma.n_planes++]=fd;
        }
        j->format=a.format;
        j->drm=fcntl(wlr_renderer_get_drm_fd(g->renderer),F_DUPFD_CLOEXEC,0);
        if (j->drm<0) goto fail;
        if (timeline && (j->fence=wlr_drm_syncobj_timeline_export_sync_file(timeline,point))<0) goto fail;
        // The private snapshot cannot be recycled. Only ordinary output
        // captures need to keep a swapchain slot locked while reading.
        if (!s->snapshot) s->hold=wlr_buffer_lock(buf);
#else
        goto fail;
#endif
    }
    if (s->snapshot) { wlr_buffer_drop(s->snapshot); s->snapshot=NULL; }
    if (s->cursor_locked) { wlr_output_lock_software_cursors(g->output,false); s->cursor_locked=false; }
    j->event=eventfd(0,EFD_CLOEXEC|EFD_NONBLOCK);
    if (j->event < 0 || !(s->event=wl_event_loop_add_fd(wl_display_get_event_loop(s->display),j->event,WL_EVENT_READABLE,completed,g))) goto fail;
    pthread_t thread;
    atomic_fetch_add(&j->refs,1);
    atomic_store(&encoder_busy,true);
    if (pthread_create(&thread,NULL,encode_worker,j)) {
        atomic_store(&encoder_busy,false);
        job_unref(j); goto fail;
    }
    pthread_detach(thread);
    return;
fail:
    if (s->region) rift_damage_all(g);
    fputs("rift: screenshot unavailable; clipboard unchanged\n",stderr);
    rift_shot_finish(g);
}
