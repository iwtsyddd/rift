#define _GNU_SOURCE
#include <wayland-client.h>
#include "xdg-shell-client-protocol.h"
#include <sys/mman.h>
#include <unistd.h>
#include <poll.h>
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#include <xkbcommon/xkbcommon.h>

static struct wl_compositor *com;
static struct wl_shm *shm;
static struct xdg_wm_base *wm;
static struct wl_display *d;
static struct wl_surface *root, *menu;
static struct xdg_surface *xs, *ms;
static struct xdg_popup *pop;
static struct xdg_toplevel *top;
static int w = 1, h = 1, lastw, lasth, paused, small, configured;
static uint32_t color;
#include "relative-pointer-client.h"
static struct wl_pointer *pointer;
static struct wl_seat *seat;
static struct wl_surface *cursor, *sub;
static struct wl_subcompositor *subcom;
static struct zwp_relative_pointer_manager_v1 *rm;
static unsigned latest, previous, button_serial;
static int constraints;
#ifdef RIFT_QA_CLIPBOARD
#include <fcntl.h>
#include "../screenshot/probe.h"
#endif
static void rel(void *d, struct zwp_relative_pointer_v1 *p, uint32_t hi, uint32_t lo, wl_fixed_t x,
                wl_fixed_t y, wl_fixed_t ux, wl_fixed_t uy) {
    printf("REL %.1f %.1f %.1f %.1f\n", wl_fixed_to_double(x), wl_fixed_to_double(y), wl_fixed_to_double(ux),
           wl_fixed_to_double(uy));
}
static const struct zwp_relative_pointer_v1_listener rel_events = {rel};
static void enter(void *d, struct wl_pointer *p, uint32_t s, struct wl_surface *ws, wl_fixed_t x,
                  wl_fixed_t y) {
    previous = latest;
    latest = s;
    printf("ENTER %s %.1f %.1f\n",
           ws == root  ? "root"
           : ws == sub ? "sub"
                       : "menu",
           wl_fixed_to_double(x), wl_fixed_to_double(y));
}
static void leave(void *d, struct wl_pointer *p, uint32_t s, struct wl_surface *ws) { puts("LEAVE"); }
static void motion(void *d, struct wl_pointer *p, uint32_t t, wl_fixed_t x, wl_fixed_t y) {
    printf("MOVE %.1f %.1f\n", wl_fixed_to_double(x), wl_fixed_to_double(y));
}
static void button(void *d, struct wl_pointer *p, uint32_t s, uint32_t t, uint32_t b, uint32_t v) {
    if (v == WL_POINTER_BUTTON_STATE_PRESSED) button_serial = s;
    printf("BTN %u %u\n", b, v);
}
static int scroll_damage;
static void axis(void *d, struct wl_pointer *p, uint32_t t, uint32_t a, wl_fixed_t v) {
    scroll_damage=1;
    if (getenv("RIFT_QA_AXIS")) printf("QAX %u %u %d\n",t,a,(int)v);
    printf("AXIS %u %.1f\n", a, wl_fixed_to_double(v));
}
static void frame(void *d, struct wl_pointer *p) {
    if (scroll_damage && root && getenv("RIFT_QA_AXIS_DAMAGE")) {
        wl_surface_damage(root,24,24,64,64); wl_surface_commit(root);
    }
    scroll_damage=0; puts("FRAME");
}
static void source(void *d, struct wl_pointer *p, uint32_t s) { printf("SOURCE %u\n", s); }
static void stop(void *d, struct wl_pointer *p, uint32_t t, uint32_t a) { printf("STOP %u %u\n",t,a); }
static void step(void *d, struct wl_pointer *p, uint32_t a, int32_t n) { printf("STEP %d\n", n); }
static void value120(void *d, struct wl_pointer *p, uint32_t a, int32_t n) {
    step(d,p,a,n);
    if (getenv("RIFT_QA_AXIS")) printf("V120 %u %d\n",a,n);
}
static void dir(void *d, struct wl_pointer *p, uint32_t a, uint32_t n) { printf("DIR %u %u\n",a,n); }
static const struct wl_pointer_listener ptr = {.enter = enter,
                                               .leave = leave,
                                               .motion = motion,
                                               .button = button,
                                               .axis = axis,
                                               .frame = frame,
                                               .axis_source = source,
                                               .axis_stop = stop,
                                               .axis_discrete = step,
                                               .axis_value120 = value120, .axis_relative_direction = dir};
static struct wl_keyboard *keyboard;
static struct xkb_state *key_state;
static void keymap(void *d, struct wl_keyboard *k, uint32_t f, int fd, uint32_t n) {
    if (f == WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1 && n) {
        char *data = mmap(NULL, n, PROT_READ, MAP_PRIVATE, fd, 0);
        if (data != MAP_FAILED) {
            struct xkb_context *ctx = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
            struct xkb_keymap *map = xkb_keymap_new_from_buffer(ctx, data, n - 1,
                XKB_KEYMAP_FORMAT_TEXT_V1, XKB_KEYMAP_COMPILE_NO_FLAGS);
            if (map) {
                xkb_state_unref(key_state);
                key_state = xkb_state_new(map);
                xkb_keymap_unref(map);
            }
            xkb_context_unref(ctx);
            munmap(data, n);
        }
    }
    close(fd);
}
static void kenter(void *d, struct wl_keyboard *k, uint32_t serial, struct wl_surface *s, struct wl_array *held) {
    printf("KENTER %s", s == root ? "root" : "other");
    uint32_t *key;
    wl_array_for_each(key, held) printf(" %u", *key);
    putchar('\n');
}
static void kleave(void *d, struct wl_keyboard *k, uint32_t serial, struct wl_surface *s) { puts("KLEAVE"); }
static void key(void *d, struct wl_keyboard *k, uint32_t serial, uint32_t time, uint32_t code, uint32_t state) {
#ifdef RIFT_QA_CLIPBOARD
    clip_serial=serial;
#endif
    printf("KEY %u %u\n", code, state);
    if (key_state && state == WL_KEYBOARD_KEY_STATE_PRESSED) {
        char sym[64];
        if (xkb_keysym_get_name(xkb_state_key_get_one_sym(key_state, code + 8), sym, sizeof(sym)) > 0)
            printf("SYM %u %s\n", code, sym);
    }
}
static void mods(void *d, struct wl_keyboard *k, uint32_t serial, uint32_t dep, uint32_t lat, uint32_t lock, uint32_t group) {
    printf("MOD %u %u %u %u\n", dep, lat, lock, group);
    if (key_state) xkb_state_update_mask(key_state, dep, lat, lock, 0, 0, group);
}
static void repeat(void *d, struct wl_keyboard *k, int32_t rate, int32_t delay) {
    printf("REPEAT %d %d\n", rate, delay);
}
static const struct wl_keyboard_listener kb_events = {keymap, kenter, kleave, key, mods, repeat};
static void caps(void *d, struct wl_seat *s, uint32_t c) {
    printf("CAP %u\n", c);
    if (!(c & WL_SEAT_CAPABILITY_KEYBOARD) && keyboard) {
        wl_keyboard_release(keyboard);
        keyboard = NULL;
    }
    if ((c & WL_SEAT_CAPABILITY_KEYBOARD) && !keyboard) {
        keyboard = wl_seat_get_keyboard(s);
        wl_keyboard_add_listener(keyboard, &kb_events, NULL);
    }
    static struct zwp_relative_pointer_v1 *relative;
    if (!(c & WL_SEAT_CAPABILITY_POINTER) && pointer) {
        if (relative) zwp_relative_pointer_v1_destroy(relative);
        relative = NULL;
        wl_pointer_release(pointer);
        pointer = NULL;
    }
    if ((c & WL_SEAT_CAPABILITY_POINTER) && !pointer) {
        pointer = wl_seat_get_pointer(s);
        wl_pointer_add_listener(pointer, &ptr, NULL);
        if (rm) {
            relative = zwp_relative_pointer_manager_v1_get_relative_pointer(rm, pointer);
            zwp_relative_pointer_v1_add_listener(relative, &rel_events, NULL);
        }
    }
}
static void sname(void *d, struct wl_seat *s, const char *n) {}
static const struct wl_seat_listener sl = {caps, sname};
static void ping(void *unused, struct xdg_wm_base *a, uint32_t serial) { xdg_wm_base_pong(a, serial); }
#ifdef RIFT_TEST_PRESENTATION
#include "presentation-probe.h"
#endif
static const struct xdg_wm_base_listener wml = {.ping = ping};
#ifdef RIFT_QA_CLIPBOARD
static struct wl_output *probe_output;
static uint32_t probe_output_name;
#endif
static void global(void *unused, struct wl_registry *r, uint32_t name, const char *iface, uint32_t version) {
#ifdef RIFT_TEST_PRESENTATION
    if (!strcmp(iface, "wp_presentation")) {
        present_clock = wl_registry_bind(r,name,&wp_presentation_interface,version<2?version:2);
        wp_presentation_add_listener(present_clock,&clock_listener,NULL);
    }
#endif
#ifdef RIFT_QA_CLIPBOARD
    if (!strcmp(iface,"wl_data_device_manager"))
        manager=wl_registry_bind(r,name,&wl_data_device_manager_interface,1);
    if (!strcmp(iface,"wl_output")) {
        probe_output=wl_registry_bind(r,name,&wl_output_interface,1);
        probe_output_name=name;
        wl_output_add_listener(probe_output,&modes,NULL);
    }
#endif
    if (!strcmp(iface, "zwp_pointer_constraints_v1"))
        constraints = 1;
    if (!strcmp(iface, "wl_seat")) {
        seat = wl_registry_bind(r, name, &wl_seat_interface, version < 9 ? version : 9);
        wl_seat_add_listener(seat, &sl, NULL);
    }
    if (!strcmp(iface, "wl_subcompositor"))
        subcom = wl_registry_bind(r, name, &wl_subcompositor_interface, 1);
    if (!strcmp(iface, "zwp_relative_pointer_manager_v1"))
        rm = wl_registry_bind(r, name, &zwp_relative_pointer_manager_v1_interface, 1);
    if (!strcmp(iface, "wl_compositor"))
        com = wl_registry_bind(r, name, &wl_compositor_interface, 4);
    if (!strcmp(iface, "wl_shm"))
        shm = wl_registry_bind(r, name, &wl_shm_interface, 1);
    if (!strcmp(iface, "xdg_wm_base")) {
        const char *asked = getenv("RIFT_QA_XDG_VERSION");
        uint32_t wanted = asked ? strtoul(asked, NULL, 10) : 2;
        assert(wanted >= 1 && wanted <= version);
        wm = wl_registry_bind(r, name, &xdg_wm_base_interface, wanted);
        xdg_wm_base_add_listener(wm, &wml, NULL);
    }
}
static void global_remove(void *unused, struct wl_registry *r, uint32_t name) {
    (void)unused; (void)r; (void)name;
#ifdef RIFT_QA_CLIPBOARD
    if (probe_output && probe_output_name==name) {
        wl_output_destroy(probe_output);
        probe_output=NULL;
    }
#endif
}
static const struct wl_registry_listener reg = {.global = global,.global_remove=global_remove};
static void release(void *_, struct wl_buffer *b) { wl_buffer_destroy(b); }
static const struct wl_buffer_listener bl = {.release = release};
static void draw_format(struct wl_surface *s, int width, int height, uint32_t argb,uint32_t format) {
    assert(width > 0 && height > 0 && width < 8000 && height < 5000);
    int fd = memfd_create("rift-fixture", 0), len = width * height * 4;
    assert(fd >= 0 && ftruncate(fd, len) == 0);
    uint32_t *p = mmap(NULL, len, PROT_WRITE, MAP_SHARED, fd, 0);
    assert(p != MAP_FAILED);
    for (int i = 0; i < width * height; i++)
        p[i] = argb;
#ifdef RIFT_QA_CLIPBOARD
    if (s==root) {
        uint32_t noise=421;
        for(int y=0;y<height;y++)for(int x=0;x<width;x++) {
            noise=noise*1664525u+1013904223u;
            p[y*width+x]= x>width*3/4 ? noise>>8 : y>height/2 ? 0x004278de : argb;
        }
    }
#endif
    munmap(p, len);
    struct wl_shm_pool *pool = wl_shm_create_pool(shm, fd, len);
    struct wl_buffer *b =
        wl_shm_pool_create_buffer(pool, 0, width, height, width * 4, format);
    wl_buffer_add_listener(b, &bl, NULL);
    wl_shm_pool_destroy(pool);
    close(fd);
    wl_surface_attach(s, b, 0, 0);
    wl_surface_damage(s, 0, 0, width, height);
    wl_surface_commit(s);
    printf("COMMIT %s %dx%d\n", s == root ? "root" : "menu", width, height);
}
static void draw(struct wl_surface *s,int width,int height,uint32_t argb) {
    draw_format(s,width,height,argb,WL_SHM_FORMAT_XRGB8888);
}
static void cfg(void *unused, struct xdg_surface *s, uint32_t serial) {
    xdg_surface_ack_configure(s, serial);
    printf("ACK %s %u %dx%d\n", s == xs ? "root" : "menu", serial, w, h);
    if (s == ms) {
        draw(menu, 48, 32, 0xffff00ff);
        return;
    }
    configured = 1;
    if (!paused) {
        lastw = small ? 80 : w;
        lasth = small ? 50 : h;
        draw(root, lastw, lasth, color);
    }
}
static const struct xdg_surface_listener xsl = {.configure = cfg};
static void tcfg(void *unused, struct xdg_toplevel *t, int width, int height, struct wl_array *states) {
    int fullscreen = 0, active = 0, maximized = 0, resizing = 0, tiled = 0;
    uint32_t *state;
    wl_array_for_each(state, states) {
        fullscreen |= *state == XDG_TOPLEVEL_STATE_FULLSCREEN;
        maximized |= *state == XDG_TOPLEVEL_STATE_MAXIMIZED;
        active |= *state == XDG_TOPLEVEL_STATE_ACTIVATED;
        resizing |= *state == XDG_TOPLEVEL_STATE_RESIZING;
        if (*state >= XDG_TOPLEVEL_STATE_TILED_LEFT && *state <= XDG_TOPLEVEL_STATE_TILED_BOTTOM)
            tiled |= 1 << (*state-XDG_TOPLEVEL_STATE_TILED_LEFT);
    }
    printf("TOP %dx%d fullscreen=%d active=%d\n", width, height, fullscreen, active);
    printf("MODE %dx%d max=%d full=%d active=%d\n", width, height, maximized, fullscreen, active);
    printf("RESIZING %d %dx%d\n", resizing, width, height);
    printf("TILED %d max=%d full=%d\n", tiled, maximized, fullscreen);
    if (width > 0)
        w = width;
    if (height > 0)
        h = height;
}
static void closed(void *unused, struct xdg_toplevel *t) { exit(0); }
static void bounds(void *unused, struct xdg_toplevel *t, int width, int height) {}
static void wm_caps(void *unused, struct xdg_toplevel *t, struct wl_array *caps) {
    unsigned mask = 0; uint32_t *cap;
    wl_array_for_each(cap,caps) {
        assert(*cap >= 1 && *cap <= 4);
        mask |= 1U << *cap;
    }
    printf("WM_CAPS %u\n", mask);
}
static const struct xdg_toplevel_listener tl = {
    .configure = tcfg, .close = closed, .configure_bounds = bounds, .wm_capabilities = wm_caps
};
static void pcfg(void *unused, struct xdg_popup *p, int x, int y, int width, int height) {
    printf("POPUP %d,%d %dx%d\n", x, y, width, height);
}
static void done(void *unused, struct xdg_popup *p) { puts("POPUP_DONE"); }
static const struct xdg_popup_listener pl = {.configure = pcfg, .popup_done = done};
static void open_menu(int grab, int seam) {
    struct xdg_positioner *pos = xdg_wm_base_create_positioner(wm);
    xdg_positioner_set_size(pos, 48, 32);
    xdg_positioner_set_anchor_rect(pos, 9, 7, 1, 1);
    xdg_positioner_set_anchor(pos, XDG_POSITIONER_ANCHOR_BOTTOM_RIGHT);
    xdg_positioner_set_gravity(pos, XDG_POSITIONER_GRAVITY_BOTTOM_RIGHT);
    if (seam) xdg_positioner_set_offset(pos, w - 10, -8);
    menu = wl_compositor_create_surface(com);
    ms = xdg_wm_base_get_xdg_surface(wm, menu);
    xdg_surface_add_listener(ms, &xsl, NULL);
    pop = xdg_surface_get_popup(ms, xs, pos);
    xdg_popup_add_listener(pop, &pl, NULL);
    if (grab) { assert(button_serial); xdg_popup_grab(pop, seat, button_serial); }
    xdg_positioner_destroy(pos);
    wl_surface_commit(menu);
}
// Independent second toplevel on the same connection/app ID. Never reuse
// root's configure handler: its dimensions and role belong to a different window.
static struct wl_surface *peer_root;
static struct xdg_surface *peer_xs;
static struct xdg_toplevel *peer_top;
static void peer_configure(void *data,struct xdg_surface *s,uint32_t serial) {
    xdg_surface_ack_configure(s,serial); draw(peer_root,64,48,color); puts("PEER_MAPPED");
}
static void peer_top_configure(void *data,struct xdg_toplevel *t,int width,int height,struct wl_array *states) {}
static const struct xdg_surface_listener peer_surface_events={.configure=peer_configure};
static const struct xdg_toplevel_listener peer_top_events={.configure=peer_top_configure,.close=closed};
static void open_peer(const char* app_id) {
    peer_root=wl_compositor_create_surface(com); peer_xs=xdg_wm_base_get_xdg_surface(wm,peer_root);
    xdg_surface_add_listener(peer_xs,&peer_surface_events,NULL); peer_top=xdg_surface_get_toplevel(peer_xs);
    xdg_toplevel_add_listener(peer_top,&peer_top_events,NULL); xdg_toplevel_set_app_id(peer_top,app_id);
    wl_surface_commit(peer_root);
}
static void create_root(const char* title,const char* app_id,int max,int full) {
    root = wl_compositor_create_surface(com);
    xs = xdg_wm_base_get_xdg_surface(wm, root);
    xdg_surface_add_listener(xs, &xsl, NULL);
    top = xdg_surface_get_toplevel(xs);
    xdg_toplevel_add_listener(top, &tl, NULL);
    xdg_toplevel_set_title(top, title);
    xdg_toplevel_set_app_id(top, app_id);
    if (max) xdg_toplevel_set_maximized(top);
    if (full) xdg_toplevel_set_fullscreen(top, NULL);
    wl_surface_commit(root);
}
int main(int argc, char **argv) {
    // poll() observes the pipe fd, not lines read ahead into stdio's buffer.
    // Back-to-back fixture commands must not strand the second line.
    setvbuf(stdin, NULL, _IONBF, 0);
    assert(argc >= 3);
    setbuf(stdout, NULL);
    color = strtoul(argv[2], NULL, 16);
    const int initial_fullscreen = argc > 3 && !strcmp(argv[3], "fullscreen");
    const int initial_max = argc > 3 && !strcmp(argv[3], "maximized");
    small = argc > 3 && !strcmp(argv[3], "small");
    d = wl_display_connect(NULL);
    assert(d);
    struct wl_registry *r = wl_display_get_registry(d);
    wl_registry_add_listener(r, &reg, NULL);
    assert(wl_display_roundtrip(d) >= 0 && com && shm && wm);
#ifdef RIFT_QA_CLIPBOARD
    assert(manager && seat); device=wl_data_device_manager_get_data_device(manager,seat);
    wl_data_device_add_listener(device,&offers,NULL);
#endif
    puts(constraints ? "HAS_CONSTRAINTS" : "NO_CONSTRAINTS");
    const char* app_id=argc>4 ? argv[4] : "rift.lifecycle-probe";
    create_root(argv[1],app_id,initial_max,initial_fullscreen);
    for (;;) {
        assert(wl_display_dispatch_pending(d) >= 0);
        wl_display_flush(d);
        struct pollfd fds[] = {{wl_display_get_fd(d), POLLIN, 0}, {0, POLLIN, 0}};
        if (poll(fds, 2, 1000) < 0)
            continue;
        if (fds[0].revents)
            assert(wl_display_dispatch(d) >= 0);
        if (fds[1].revents) {
            char cmd[64];
            if (!fgets(cmd, sizeof cmd, stdin))
                return 0;
#ifdef RIFT_TEST_PRESENTATION
            if (!strncmp(cmd,"translucent-cover",17)) {
                sub=wl_compositor_create_surface(com);
                pace_cover=wl_subcompositor_get_subsurface(subcom,sub,root);
                wl_subsurface_set_position(pace_cover,0,0);
                draw_format(sub,w,h,0x80200010,WL_SHM_FORMAT_ARGB8888);
                wl_surface_commit(root);puts("TRANSCOVER");
            }
            if (!strncmp(cmd,"opaque-claim",12)) {
                struct wl_region *opaque=wl_compositor_create_region(com);
                wl_region_add(opaque,0,0,w,h);
                wl_surface_set_opaque_region(sub,opaque);wl_region_destroy(opaque);
                draw_format(sub,w,h,0xff8822ff,WL_SHM_FORMAT_ARGB8888);
                wl_surface_commit(root);puts("OPAQUECLAIM");
            }
            if (!strncmp(cmd,"cover-root",10)) {
                sub=wl_compositor_create_surface(com);
                pace_cover=wl_subcompositor_get_subsurface(subcom,sub,root);
                wl_subsurface_set_position(pace_cover,0,0);draw(sub,w,h,0xff8822ff);wl_surface_commit(root);
                puts("COVER");
            }
            if (!strncmp(cmd,"uncover-root",12)) {
                wl_subsurface_destroy(pace_cover);wl_surface_destroy(sub);sub=NULL;wl_surface_commit(root);puts("UNCOVER");
            }
            if (!strncmp(cmd,"feedback-root",13)) test_feedback(root);
            if (!strncmp(cmd,"feedback-menu",13)) test_feedback(menu);
            if (!strncmp(cmd,"feedback-replace",16)) { test_feedback(root); test_feedback(root); }
            if (!strncmp(cmd,"callback-only",13)) {
                wl_callback_add_listener(wl_surface_frame(root),&cb_listener,NULL);wl_surface_commit(root);
            }
#endif
#ifdef RIFT_QA_CLIPBOARD
            uint32_t next_color;
            if (sscanf(cmd,"frame-color %x",&next_color)==1 && configured) {
                color=next_color;
                wl_callback_add_listener(wl_surface_frame(root),&color_listener,NULL);
                draw(root,lastw,lasth,color);
                wl_display_roundtrip(d);
                printf("FRAME COLOR %06x\n",color);
            }
            clip_command(cmd);
#endif
            if (!strncmp(cmd, "pause", 5)) {
                paused = 1;
                puts("PAUSE");
            }
            if (!strncmp(cmd, "resume", 6)) {
                paused = 0;
                if (configured) draw(root, small ? 80 : w, small ? 50 : h, color);
            }
            if (!strncmp(cmd, "sub", 3)) {
                sub = wl_compositor_create_surface(com);
                struct wl_subsurface *ss = wl_subcompositor_get_subsurface(subcom, sub, root);
                wl_subsurface_set_position(ss, 60, 55);
                draw(sub, 30, 30, 0xff8822ff);
                wl_surface_commit(root);
            }
            if (!strncmp(cmd, "stale", 5)) {
                wl_pointer_set_cursor(pointer, previous, NULL, 0, 0);
                puts("STALE");
            }
            if (!strncmp(cmd, "hole", 4)) {
                struct wl_region *r = wl_compositor_create_region(com);
                wl_region_add(r, 0, 0, 6, 6);
                wl_surface_set_input_region(sub, r);
                wl_region_destroy(r);
                wl_surface_commit(sub);
                wl_surface_commit(root);
            }
            if (!strncmp(cmd, "show", 4)) {
                if (!cursor)
                    cursor = wl_compositor_create_surface(com);
                wl_pointer_set_cursor(pointer, latest, cursor, 1, 1);
                draw(cursor, 12, 12, 0xff11fe22);
                puts("SHOW");
            }
            if (!strncmp(cmd, "hide", 4)) {
                wl_pointer_set_cursor(pointer, latest, NULL, 0, 0);
                puts("HIDE");
            }
            if (!strncmp(cmd, "menu", 4))
                open_menu(0, 0);
            if (!strncmp(cmd, "seam", 4)) open_menu(0, 1);
            if (!strncmp(cmd, "recolor", 7)) draw(menu, 48, 32, 0xffac7700);
            if (!strncmp(cmd, "dismiss", 7) && pop) {
                xdg_popup_destroy(pop); pop = NULL;
                xdg_surface_destroy(ms); ms = NULL;
                wl_surface_destroy(menu); menu = NULL;
                puts("DISMISSED");
            }
            if (!strncmp(cmd, "grab", 4))
                open_menu(1, 0);
            int min_w,min_h,max_w,max_h;
            if (sscanf(cmd,"limits %d %d %d %d",&min_w,&min_h,&max_w,&max_h)==4) {
                xdg_toplevel_set_min_size(top,min_w,min_h);
                xdg_toplevel_set_max_size(top,max_w,max_h);
                wl_surface_commit(root);
                puts("LIMITS");
            }
            if (!strncmp(cmd, "minimize", 8)) xdg_toplevel_set_minimized(top);
            if (!strncmp(cmd, "maximize", 8)) xdg_toplevel_set_maximized(top);
            if (!strncmp(cmd, "unmaximize", 10)) xdg_toplevel_unset_maximized(top);
            if (!strncmp(cmd, "full", 4)) xdg_toplevel_set_fullscreen(top, NULL);
            if (!strncmp(cmd, "normal", 6)) xdg_toplevel_unset_fullscreen(top);
            if (!strncmp(cmd, "unmap", 5)) {
                configured = 0;
                wl_surface_attach(root, NULL, 0, 0);
                wl_surface_commit(root);
                puts("UNMAP");
            }
            if (!strncmp(cmd, "remap", 5)) {
                wl_surface_commit(root);
                puts("REMAP");
            }
            if (!strncmp(cmd, "sync", 4)) {
                assert(wl_display_roundtrip(d) >= 0);
                assert(wl_display_roundtrip(d) >= 0);
                puts("SYNC");
            }
            // Tray toolkits can release the entire role, not just its buffer.
            if (!strncmp(cmd,"open-peer",9)) open_peer(app_id);
            if (!strncmp(cmd,"drop-peer",9)) {
                xdg_toplevel_destroy(peer_top); xdg_surface_destroy(peer_xs); wl_surface_destroy(peer_root);
                puts("PEER_DROPPED");
            }
            if (!strncmp(cmd,"drop-role",9)) {
                xdg_toplevel_destroy(top); xdg_surface_destroy(xs); wl_surface_destroy(root);
                top=NULL; xs=NULL; root=NULL; configured=0;
                puts("DROPPED");
            }
            if (!strncmp(cmd,"new-role",8)) create_root(argv[1],app_id,0,0);
            if (!strncmp(cmd, "quit", 4))
                return 0;
        }
    }
}
