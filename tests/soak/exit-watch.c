/* Private acceptance observer: count uploads that cannot reach a frame.
 * Injected only into the isolated Soak process; never linked into Rift. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <wayland-server-core.h>
#include <wlr/render/wlr_texture.h>

static int stopped;
static unsigned uploads;

// The test supplies this observer as its only LD_PRELOAD. A Kitty launched by
// the measured compositor must not inherit the observer into its shell.
__attribute__((constructor)) static void private_compositor_only(void) {
    unsetenv("LD_PRELOAD");
}

void wl_display_run(struct wl_display *d) {
    void (*run)(struct wl_display *) = dlsym(RTLD_NEXT, "wl_display_run");
    if (!run) abort();
    run(d);
    stopped = 1;
}

struct wlr_texture *wlr_texture_from_pixels(struct wlr_renderer *r,
        uint32_t f, uint32_t s, uint32_t w, uint32_t h, const void *p) {
    struct wlr_texture *(*load)(struct wlr_renderer *, uint32_t, uint32_t,
            uint32_t, uint32_t, const void *) = dlsym(RTLD_NEXT, "wlr_texture_from_pixels");
    if (!load) abort();
    if (stopped) ++uploads;
    return load(r, f, s, w, h, p);
}

__attribute__((destructor)) static void report(void) {
    if (stopped) fprintf(stderr, "QA post-loop uploads: %u\n", uploads);
}
