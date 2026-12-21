/* Included only by the isolated timing test client. */
#include "presentation-client.h"
static struct wp_presentation *present_clock;
static unsigned ticket;
static struct wl_subsurface *pace_cover;
static void clock_id(void *d, struct wp_presentation *p, uint32_t c) {
    (void)d;(void)p; printf("CLOCK_ID %u\n",c);
}
static const struct wp_presentation_listener clock_listener={clock_id};
static void on_output(void *d, struct wp_presentation_feedback *f, struct wl_output *o) {
    (void)d;(void)f;(void)o;
}
static void shown(void *d, struct wp_presentation_feedback *f, uint32_t hi, uint32_t lo,
        uint32_t ns,uint32_t refresh,uint32_t sh,uint32_t sl,uint32_t flags) {
    (void)sh;(void)sl;
    printf("PRESENTED %u %llu %u %u %u\n",(unsigned)(uintptr_t)d,
            ((unsigned long long)hi<<32)|lo, ns, refresh, flags);
    wp_presentation_feedback_destroy(f);
}
static void discarded(void *d, struct wp_presentation_feedback *f) {
    printf("DISCARDED %u\n",(unsigned)(uintptr_t)d);
    wp_presentation_feedback_destroy(f);
}
static const struct wp_presentation_feedback_listener feedback_listener={on_output,shown,discarded};
static void pace_done(void *d,struct wl_callback *cb,uint32_t t){
    (void)d; printf("CALLBACK %u\n",t);wl_callback_destroy(cb);
}
static const struct wl_callback_listener cb_listener={pace_done};
static void test_feedback(struct wl_surface *s) {
    assert(present_clock && s);
    struct wp_presentation_feedback *f=wp_presentation_feedback(present_clock,s);
    wp_presentation_feedback_add_listener(f,&feedback_listener,(void *)(uintptr_t)++ticket);
    wl_surface_damage(s, 8, 8, 16, 16);
    wl_surface_commit(s);
}
