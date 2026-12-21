/* Private headless wlroots 0.20 test parent. No host Wayland socket, DRM backend or libinput seat.
 * Accepts key events on its inherited pipe only. Headless presentation events
 * are labeled virtual (not a monitor or hardware timing measurement). */
#define _POSIX_C_SOURCE 200809L
#ifdef NDEBUG
#error "Acceptance checks must not be compiled out"
#endif
#include <assert.h>
#include "../pointer/axis-samples.h"
#include <fcntl.h>
#include <linux/input-event-codes.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <wlr/backend/headless.h>
#include <wlr/interfaces/wlr_keyboard.h>
#include <wlr/render/allocator.h>
#include <wlr/render/pixman.h>
#include <wlr/config.h>
#if WLR_HAS_VULKAN_RENDERER
#include <wlr/render/vulkan.h>
#endif
#include <wlr/types/wlr_compositor.h>
#include <wlr/types/wlr_data_device.h>
#include <wlr/types/wlr_output_layout.h>
#include <wlr/types/wlr_presentation_time.h>
#include <wlr/types/wlr_scene.h>
#include <wlr/types/wlr_screencopy_v1.h>
#include <wlr/types/wlr_seat.h>
#include <wlr/types/wlr_subcompositor.h>
#include <wlr/types/wlr_xdg_output_v1.h>
#include <wlr/types/wlr_xdg_shell.h>
#include <xkbcommon/xkbcommon.h>

static unsigned W = 1280, H = 720;
static struct wl_display *d;
static struct wlr_scene *s;
static struct wlr_output *o;
static struct wlr_scene_output *so;
static struct wlr_keyboard kb;
static bool keyboard_qa;
static struct wlr_seat *seat;
static struct wlr_xdg_toplevel *t;
static struct wl_listener lf, lp, lt, lc, lm, ld, lk, lmods;
static uint64_t ns(void) {
  struct timespec n;
  clock_gettime(CLOCK_MONOTONIC, &n);
  return 1000000000ull * n.tv_sec + n.tv_nsec;
}
static void frame(struct wl_listener *l, void *x) {
  (void)l;
  (void)x;
  assert(wlr_scene_output_commit(so, NULL));
  struct timespec n;
  clock_gettime(CLOCK_MONOTONIC, &n);
  wlr_scene_output_send_frame_done(so, &n);
}
static void present(struct wl_listener *l, void *x) {
  (void)l;
  struct wlr_output_event_present *e = x;
  if (e->presented)
    printf("P %llu %u\n", (unsigned long long)ns(), e->commit_seq);
}
static void key(struct wl_listener *l, void *x) {
  (void)l;
  struct wlr_keyboard_key_event *e = x;
  wlr_seat_keyboard_notify_key(seat, e->time_msec, e->keycode, e->state);
}
static void mods(struct wl_listener *l, void *x) {
  (void)l;
  (void)x;
  if (keyboard_qa) printf("M %u %u %u %u\n", kb.modifiers.depressed, kb.modifiers.latched, kb.modifiers.locked, kb.modifiers.group);
  wlr_seat_keyboard_notify_modifiers(seat, &kb.modifiers);
}
static void commit(struct wl_listener *l, void *x) {
  (void)l;
  (void)x;
  if (t->base->initial_commit) {
    wlr_xdg_toplevel_set_size(t, W, H);
    wlr_xdg_toplevel_set_activated(t, true);
  }
  if (t->base->surface->current.committed & WLR_SURFACE_STATE_BUFFER) {
    unsigned long long when = ns();
    printf("B %llu %dx%d\n", when, t->base->surface->current.width, t->base->surface->current.height);
    if (getenv("RIFT_QA_DAMAGE")) {
      int n = 0;
      const pixman_box32_t *rects = pixman_region32_rectangles(&t->base->surface->buffer_damage, &n);
      unsigned long long area = 0;
      for (int i = 0; i < n; ++i)
        area += (unsigned long long)(rects[i].x2 - rects[i].x1) * (rects[i].y2 - rects[i].y1);
      printf("D %llu %llu\n", when, area);
    }
  }
}
static void map(struct wl_listener *l, void *x) {
  (void)l;
  (void)x;
  assert(t->app_id && !strcmp(t->app_id, "org.rift.Nested"));
  wlr_seat_keyboard_notify_enter(seat, t->base->surface, kb.keycodes,
                                 kb.num_keycodes, &kb.modifiers);
  if (W!=1280 || H!=720) {
    // The nested backend maps its initial 1280x720 buffer before subscribing
    // to later resizes. Send the test size once the wrapper exists.
    wlr_xdg_toplevel_set_size(t, W, H);
    wlr_xdg_surface_schedule_configure(t->base);
  }
  puts("MAPPED");
}
static void gone(struct wl_listener *l, void *x) {
  (void)l;
  (void)x;
  wl_list_remove(&lc.link);
  wl_list_remove(&lm.link);
  wl_list_remove(&ld.link);
  t = NULL;
  puts("GONE");
}
#define LIST(sig, lis, fn)                                                     \
  do {                                                                         \
    (lis).notify = fn;                                                         \
    wl_signal_add(sig, &(lis));                                                \
  } while (0)
static void top(struct wl_listener *l, void *x) {
  (void)l;
  assert(!t);
  t = x;
  assert(wlr_scene_xdg_surface_create(&s->tree, t->base));
  LIST(&t->base->surface->events.commit, lc, commit);
  LIST(&t->base->surface->events.map, lm, map);
  LIST(&t->events.destroy, ld, gone);
}
static void layout(const char *names) {
  struct xkb_context *ctx = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
  assert(ctx);
  const struct xkb_rule_names rules = {.layout = names, .options = "grp:alt_shift_toggle"};
  struct xkb_keymap *map = xkb_keymap_new_from_names(ctx, &rules, XKB_KEYMAP_COMPILE_NO_FLAGS);
  assert(map && wlr_keyboard_set_keymap(&kb, map));
  xkb_keymap_unref(map);
  xkb_context_unref(ctx);
}
static void bad_keyboard_event(bool keymap) {
  struct wlr_seat_client *client = seat->keyboard_state.focused_client;
  assert(client);
  const int fd = keymap ? open("/dev/null", O_RDONLY | O_CLOEXEC) : -1;
  assert(!keymap || fd >= 0);
  struct wl_resource *resource;
  wl_resource_for_each(resource, &client->keyboards) {
    if (keymap) wl_keyboard_send_keymap(resource, WL_KEYBOARD_KEYMAP_FORMAT_NO_KEYMAP, fd, 0);
    else wl_keyboard_send_modifiers(resource, wlr_seat_client_next_serial(client), 0, 0, 0, UINT32_MAX);
  }
  if (keymap) close(fd);
}
static int input(int fd, uint32_t mask, void *x) {
  (void)x;
  if (mask & (WL_EVENT_HANGUP | WL_EVENT_ERROR)) {
    wl_display_terminate(d);
    return 0;
  }
  uint8_t b[128];
  ssize_t n = read(fd, b, sizeof(b));
  if (n <= 0) {
    wl_display_terminate(d);
    return 0;
  }
  for (int i = 0; i < n; ++i) {
    // QA-only extension: zero then two little-endian uint16 coordinates.
    // Send a complete click only to our mapped private wrapper.
    static uint8_t xy[4]; static unsigned wanted; static bool resize;
    if (wanted) {
      xy[4-wanted]=b[i];
      if (--wanted==0 && t && t->base->surface->mapped) {
        if (resize) {
          const unsigned w=xy[0]+256*xy[1], h=xy[2]+256*xy[3];
          assert(w && h && w<=W && h<=H);
          wlr_xdg_toplevel_set_size(t,w,h);
          wlr_xdg_surface_schedule_configure(t->base);
          continue;
        }
        // High two x bits: 0 click, 1 down, 2 up, 3 motion only.
        unsigned action=xy[1] >> 6;
        double px=xy[0]+256*(xy[1]&63),py=xy[2]+256*xy[3];
        assert(px<W && py<H);
        uint32_t time=(uint32_t)(ns()/1000000);
        wlr_seat_pointer_notify_enter(seat,t->base->surface,px,py);
        wlr_seat_pointer_notify_motion(seat,time,px,py);
        if (!action || action==1) wlr_seat_pointer_notify_button(seat,time,BTN_LEFT,WL_POINTER_BUTTON_STATE_PRESSED);
        if (!action || action==2) wlr_seat_pointer_notify_button(seat,time,BTN_LEFT,WL_POINTER_BUTTON_STATE_RELEASED);
        wlr_seat_pointer_notify_frame(seat);
      }
      continue;
    }
    // 0x80 is keycode zero pressed (not a real key). The keyboard test uses
    // it for explicit host focus/capability changes, never an actual seat.
    static bool keyboard_command;
    if (keyboard_command || (keyboard_qa && b[i] == 128)) {
      if (!keyboard_command) { keyboard_command = true; continue; }
      keyboard_command = false;
      assert(t && t->base->surface->mapped);
      switch (b[i]) {
      case 1: wlr_seat_keyboard_notify_clear_focus(seat); break;
      case 2: wlr_seat_keyboard_notify_enter(seat, t->base->surface, kb.keycodes,
                                              kb.num_keycodes, &kb.modifiers); break;
      case 3: wlr_seat_keyboard_notify_clear_focus(seat);
              wlr_seat_set_capabilities(seat, WL_SEAT_CAPABILITY_POINTER); break;
      case 4: wlr_seat_set_capabilities(seat, WL_SEAT_CAPABILITY_POINTER | WL_SEAT_CAPABILITY_KEYBOARD);
              wlr_seat_keyboard_notify_enter(seat, t->base->surface, kb.keycodes,
                                              kb.num_keycodes, &kb.modifiers); break;
      case 5: layout("us"); break;
      case 6: layout("us,ru,de"); break;
      case 7: layout("de,ru,us"); break;
      case 8: bad_keyboard_event(true); break;
      case 9: bad_keyboard_event(false); break;
      case 10: wlr_seat_keyboard_notify_modifiers(seat, &kb.modifiers); break;
      default: assert(!"unknown QA keyboard command");
      }
      continue;
    }
    if (b[i]==254 && getenv("RIFT_QA_AXIS")) {
      for (size_t j=0;j<sizeof(rift_axis_trace)/sizeof(*rift_axis_trace);++j) {
        const struct rift_test_axis *a=&rift_axis_trace[j];
        wlr_seat_pointer_notify_axis(seat,a->time,a->axis,a->delta,a->v120,a->source,a->direction);
        if (a->frame_end) wlr_seat_pointer_notify_frame(seat);
      }
      continue;
    }
    // 0xff reserves key 127 press for a wrapper resize in the harness.
    if (!b[i] || b[i]==255) {resize=b[i]==255;wanted=4;continue;}
    unsigned k = b[i] & 127;
    unsigned v = b[i] >> 7;
    struct wlr_keyboard_key_event e = {.keycode = k,
                                       .state = v,
                                       .update_state = true,
                                       .time_msec = ns() / 1000000};
    wlr_keyboard_notify_key(&kb, &e);
  }
  return 0;
}
static int stop(int signo, void *display) {
  (void)signo;
  wl_display_terminate(display);
  return 0;
}
int main(int argc, char **argv) {
  // Optional private test output dimensions. No host configuration involved.
  if (argc != 1) {
    char extra;
    assert(argc == 2 && sscanf(argv[1], "%ux%u%c", &W, &H, &extra) == 2 &&
           W && H && W <= 4096 && H <= 4096);
  }
  assert(!getenv("WAYLAND_DISPLAY") && !getenv("WAYLAND_SOCKET") &&
         !getenv("DISPLAY"));
  setvbuf(stdout, NULL, _IOLBF, 0);
  d = wl_display_create();
  assert(d);
  struct wl_event_loop *loop = wl_display_get_event_loop(d);
  struct wlr_backend *b = wlr_headless_backend_create(loop);
  assert(b);
  struct wlr_renderer *r = NULL;
  const char *node = getenv("RIFT_QA_RENDER_NODE");
  if (node) {
#if WLR_HAS_VULKAN_RENDERER
    // Optional GPU-only renderer for the same headless output. Accept a
    // numbered render node, never a KMS/card or physical input device.
    unsigned index; char extra;
    assert(sscanf(node, "/dev/dri/renderD%u%c", &index, &extra) == 1 && index >= 128 && index <= 255);
    char path[64];
    snprintf(path, sizeof(path), "/dev/dri/renderD%u", index);
    assert(strcmp(path, node) == 0);
    int fd = open(path, O_RDWR | O_CLOEXEC | O_NOFOLLOW);
    assert(fd >= 0);
    r = wlr_vk_renderer_create_with_drm_fd(fd);
    close(fd);
    assert(r && wlr_renderer_init_wl_display(r, d));
#else
    fputs("QA: Vulkan not available in wlroots\n", stderr);
    return 1;
#endif
  } else {
    r = wlr_pixman_renderer_create();
    assert(r && wlr_renderer_init_wl_shm(r, d));
  }
  struct wlr_allocator *a = wlr_allocator_autocreate(b, r);
  assert(a);
  assert(wlr_compositor_create(d, 6, r) && wlr_subcompositor_create(d) &&
         wlr_data_device_manager_create(d));
  struct wlr_xdg_shell *shell = wlr_xdg_shell_create(d, 6);
  assert(shell);
  LIST(&shell->events.new_toplevel, lt, top);
  assert(wlr_screencopy_manager_v1_create(d));
  assert(wlr_presentation_create(d, b, 2));
  seat = wlr_seat_create(d, "qa-virtual");
  static const struct wlr_keyboard_impl impl = {.name = "qa-virtual"};
  wlr_keyboard_init(&kb, &impl, "private pipe keyboard");
  struct xkb_context *ctx = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
  keyboard_qa = getenv("RIFT_QA_KEYBOARD") != NULL;
  struct xkb_rule_names rules = {.layout = keyboard_qa ? "us,ru" : "us",
                                 .options = keyboard_qa ? "grp:alt_shift_toggle" : NULL};
  struct xkb_keymap *km =
      xkb_keymap_new_from_names(ctx, &rules, XKB_KEYMAP_COMPILE_NO_FLAGS);
  assert(wlr_keyboard_set_keymap(&kb, km));
  wlr_keyboard_set_repeat_info(&kb, 0, 500);
  wlr_seat_set_keyboard(seat, &kb);
  wlr_seat_set_capabilities(seat, WL_SEAT_CAPABILITY_KEYBOARD | WL_SEAT_CAPABILITY_POINTER);
  LIST(&kb.events.key, lk, key);
  LIST(&kb.events.modifiers, lmods, mods);
  o = wlr_headless_add_output(b, W, H);
  assert(o && wlr_output_init_render(o, a, r));
  s = wlr_scene_create();
  assert(s);
  struct wlr_output_layout *layout = wlr_output_layout_create(d);
  assert(wlr_xdg_output_manager_v1_create(d, layout));
  struct wlr_scene_output_layout *sol =
      wlr_scene_attach_output_layout(s, layout);
  assert(wlr_backend_start(b));
  struct wlr_output_state state;
  wlr_output_state_init(&state);
  wlr_output_state_set_enabled(&state, true);
  unsigned refresh=60000;
  if (getenv("RIFT_QA_REFRESH_MHZ")) {
    char extra; assert(sscanf(getenv("RIFT_QA_REFRESH_MHZ"),"%u%c",&refresh,&extra)==1
      && refresh>=60000 && refresh<=260000);
  }
  wlr_output_state_set_custom_mode(&state, W, H, (int)refresh);
  assert(wlr_output_commit_state(o, &state));
  wlr_output_state_finish(&state);
  struct wlr_output_layout_output *lo = wlr_output_layout_add(layout, o, 0, 0);
  so = wlr_scene_output_create(s, o);
  assert(lo && so);
  wlr_scene_output_layout_add_output(sol, lo, so);
  LIST(&o->events.frame, lf, frame);
  LIST(&o->events.present, lp, present);
  assert(wl_display_add_socket(d, "qa-outer") == 0);
  assert(
      wl_event_loop_add_fd(loop, STDIN_FILENO, WL_EVENT_READABLE, input, NULL));
  assert(wl_event_loop_add_signal(loop, SIGINT, stop, d));
  assert(wl_event_loop_add_signal(loop, SIGTERM, stop, d));
  puts("READY");
  wl_display_run(d);
  wl_display_destroy_clients(d);
  wl_list_remove(&lt.link);
  wl_list_remove(&lf.link);
  wl_list_remove(&lp.link);
  wl_list_remove(&lk.link);
  wl_list_remove(&lmods.link);
  wlr_seat_set_keyboard(seat, NULL);
  wlr_keyboard_finish(&kb);
  xkb_keymap_unref(km);
  xkb_context_unref(ctx);
  wlr_scene_node_destroy(&s->tree.node);
  wlr_output_layout_destroy(layout);
  wlr_backend_destroy(b);
  wlr_allocator_destroy(a);
  wlr_renderer_destroy(r);
  wl_display_destroy(d);
  puts("DONE");
  return 0;
}
