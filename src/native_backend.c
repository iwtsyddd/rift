#include "native_backend.h"
#include "output.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef RIFT_HAS_NATIVE
#include <linux/kd.h>
#include <linux/vt.h>
#include <sys/ioctl.h>
#include <sys/sysmacros.h>
#include <unistd.h>
#include <wlr/backend/drm.h>
#include <wlr/backend/libinput.h>
#include <wlr/backend/session.h>

static bool has_env(const char *name) {
    const char *s = getenv(name);
    return s && *s;
}

bool rift_native_preflight(void) {
    const char *type = getenv("XDG_SESSION_TYPE");
    if (has_env("WAYLAND_DISPLAY") || has_env("WAYLAND_SOCKET") || has_env("DISPLAY") ||
            has_env("SSH_CONNECTION") || (type && *type && strcmp(type, "tty") != 0 && strcmp(type, "unspecified") != 0)) {
        fputs("rift: --native requires a local text VT; refusing a graphical or remote session\n", stderr);
        return false;
    }
    unsigned dev = 0;
    int mode = -1;
    struct vt_stat vt = {0};
    if (geteuid() == 0 || tcgetpgrp(STDIN_FILENO) != getpgrp() ||
            ioctl(STDIN_FILENO, TIOCGDEV, &dev) < 0 || major(dev) != 4 ||
            ioctl(STDIN_FILENO, VT_GETSTATE, &vt) < 0 || !vt.v_active || minor(dev) != vt.v_active ||
            ioctl(STDIN_FILENO, KDGETMODE, &mode) < 0 || mode != KD_TEXT) {
        fputs("rift: --native requires the foreground of your active text VT as a normal user\n", stderr);
        return false;
    }
    return true;
}

bool rift_native_backends(struct rift_output *g, struct wl_event_loop *loop) {
    g->session = wlr_session_create(loop);
    if (!g->session || !g->session->active) {
        fputs("rift: cannot acquire the active local seat via libseat (logind or seatd)\n", stderr);
        return false;
    }
    struct wlr_device *gpu = NULL;
    if (wlr_session_find_gpus(g->session, 1, &gpu) != 1) {
        fputs("rift: no usable DRM/KMS device on this seat\n", stderr);
        return false;
    }
    g->backend = wlr_drm_backend_create(g->session, gpu, NULL);
    if (!g->backend) {
        // The DRM constructor may have already closed gpu on its error path.
        // Session teardown closes any remaining device; never close it twice.
        fputs("rift: cannot initialize DRM/KMS on the selected GPU\n", stderr);
        return false;
    }
    g->input = wlr_libinput_backend_create(g->session);
    if (!g->input) {
        fputs("rift: cannot initialize the libinput backend on this seat\n", stderr);
        return false;
    }
    g->input_added = &g->input->events.new_input;
    g->input_destroy = &g->input->events.destroy;
    g->activation = &g->session->events.active;
    return true;
}
bool rift_native_set_mode(struct wlr_output *out, struct wlr_output_state *state) {
    struct wlr_output_mode *mode = wlr_output_preferred_mode(out);
    if (!mode) return false;
    wlr_output_state_set_mode(state, mode);
    return true;
}
bool rift_native_start_input(struct rift_output *g) { return wlr_backend_start(g->input); }
bool rift_native_owns_vt(void) {
    unsigned dev=0;
    struct vt_stat vt={0};
    return ioctl(STDIN_FILENO,TIOCGDEV,&dev)==0 && major(dev)==4 &&
        ioctl(STDIN_FILENO,VT_GETSTATE,&vt)==0 && vt.v_active && vt.v_active==minor(dev);
}
bool rift_native_active(const struct rift_output *g) { return !g->session || g->session->active; }
bool rift_native_switch_vt(const struct rift_output *g, unsigned vt) {
    return g->session && g->session->active && wlr_session_change_vt(g->session, vt);
}
void rift_native_finish(struct rift_output *g) {
    if (g->input) wlr_backend_destroy(g->input);
    if (g->session) wlr_session_destroy(g->session);
}
#else
bool rift_native_preflight(void) {
    fputs("rift: --native unavailable: build on Linux with wlroots DRM, libinput and session support\n", stderr);
    return false;
}
bool rift_native_backends(struct rift_output *g, struct wl_event_loop *loop) { (void)g; (void)loop; return false; }
bool rift_native_set_mode(struct wlr_output *out, struct wlr_output_state *state) { (void)out; (void)state; return false; }
bool rift_native_start_input(struct rift_output *g) { (void)g; return false; }
bool rift_native_owns_vt(void) { return false; }
bool rift_native_active(const struct rift_output *g) { (void)g; return true; }
bool rift_native_switch_vt(const struct rift_output *g, unsigned vt) { (void)g; (void)vt; return false; }
void rift_native_finish(struct rift_output *g) { (void)g; }
#endif
