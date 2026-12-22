/* Test binary only: in-memory keyboards/pointers and a headless output. This
 * translation unit replaces native_backend.c; it cannot acquire a real seat. */
#include "native_backend.h"
#include "output.h"
#include "../pointer/axis-samples.h"
#include <stdio.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <wlr/backend/headless.h>
#include <wlr/types/wlr_screencopy_v1.h>
#include <wlr/types/wlr_output_layout.h>
#include <wlr/types/wlr_xdg_output_v1.h>
#include <wlr/interfaces/wlr_keyboard.h>
#include <wlr/interfaces/wlr_pointer.h>

static struct wl_signal activation;
static bool active = true, reject_commit;
bool __real_wlr_output_commit_state(struct wlr_output*,const struct wlr_output_state*);
bool __wrap_wlr_output_commit_state(struct wlr_output* out,const struct wlr_output_state* state) {
    if (reject_commit && (state->committed & WLR_OUTPUT_STATE_BUFFER)) {
        reject_commit=false; errno=EACCES; return false;
    }
    return __real_wlr_output_commit_state(out,state);
}
bool rift_native_owns_vt(void) { return active; }
static struct wlr_keyboard keys[2];
static struct wlr_pointer mice[2];
static bool keyboard[2], mouse[2];
static const struct wlr_keyboard_impl key_impl = {.name="rift-test"};
static const struct wlr_pointer_impl mouse_impl = {.name="rift-test"};
static struct wl_event_loop *loop;
static struct wl_event_source *commands;
static void attach(struct rift_output *g, bool is_key, unsigned i) {
    if (is_key && !keyboard[i]) {
        wlr_keyboard_init(&keys[i], &key_impl, "fixture"); keyboard[i] = true;
        wl_signal_emit_mutable(g->input_added, &keys[i].base);
    } else if (!is_key && !mouse[i]) {
        wlr_pointer_init(&mice[i], &mouse_impl, "fixture"); mouse[i] = true;
        wl_signal_emit_mutable(g->input_added, &mice[i].base);
    }
}
static void detach(bool is_key, unsigned i) {
    if (is_key && keyboard[i]) { wlr_keyboard_finish(&keys[i]); keyboard[i]=false; }
    if (!is_key && mouse[i]) { wlr_pointer_finish(&mice[i]); mouse[i]=false; }
}
static int command(int fd, uint32_t mask, void *data) {
    (void)fd; (void)mask;
    struct rift_output *g = data;
    char line[128];
    if (!fgets(line,sizeof(line),stdin)) { wl_event_source_remove(commands); commands=NULL; return 0; }
    unsigned i=0,k=0,v=0;
    double x=0, y=0;
    if (sscanf(line,"key %u %u %u",&i,&k,&v)==3 && i<2 && keyboard[i]) {
        struct wlr_keyboard_key_event e={.time_msec=101,.keycode=k,.state=v,.update_state=true};
        wlr_keyboard_notify_key(&keys[i],&e);
    } else if (sscanf(line,"button %u %u %u",&i,&k,&v)==3 && i<2 && mouse[i]) {
        struct wlr_pointer_button_event e={.time_msec=102,.pointer=&mice[i],.button=k,.state=v};
        wlr_pointer_notify_button(&mice[i], &e);
        wl_signal_emit_mutable(&mice[i].events.frame, &mice[i]);
    } else if (sscanf(line,"move %lf %lf",&x,&y)==2 && mouse[0]) {
        struct wlr_pointer_motion_event e={.time_msec=103,.pointer=mice,.delta_x=x,.delta_y=y,.unaccel_dx=x,.unaccel_dy=y};
        wl_signal_emit_mutable(&mice[0].events.motion, &e);
        wl_signal_emit_mutable(&mice[0].events.frame, mice);
    } else if (sscanf(line,"warp %lf %lf",&x,&y)==2 && mouse[0]) {
        struct wlr_pointer_motion_absolute_event e={.time_msec=104,.pointer=mice,.x=x,.y=y};
        wl_signal_emit_mutable(&mice[0].events.motion_absolute, &e);
        wl_signal_emit_mutable(&mice[0].events.frame, mice);
    } else if (!strncmp(line,"axis-trace",10) && mouse[0]) {
        for (size_t j=0;j<sizeof(rift_axis_trace)/sizeof(*rift_axis_trace);++j) {
            const struct rift_test_axis *a=&rift_axis_trace[j];
            struct wlr_pointer_axis_event e={.time_msec=a->time,.pointer=mice,.delta=a->delta,
                .delta_discrete=a->v120,.orientation=a->axis,.source=a->source,.relative_direction=a->direction};
            wl_signal_emit_mutable(&mice[0].events.axis,&e);
            if (a->frame_end) wl_signal_emit_mutable(&mice[0].events.frame,mice);
        }
    } else if (!strncmp(line,"scroll",6) && mouse[0]) {
        struct wlr_pointer_axis_event e={.time_msec=105,.pointer=mice,.delta=15,.delta_discrete=120};
        wl_signal_emit_mutable(&mice[0].events.axis,&e); wl_signal_emit_mutable(&mice[0].events.frame,mice);
    } else if (sscanf(line,"feedback-toast %u",&v)==1 && v<=2 && g->output) {
        // Test the production atlas upload and translated/cropped card draw
        // without relying on notification placement or the host D-Bus service.
        int w=0,h=0;rift_output_size(g,&w,&h);
        uint32_t *pixels=calloc((size_t)(w+2)*h,sizeof(*pixels));
        if(pixels){
            for(int y=0;y<h;++y)for(int x=1;x<=w;++x)
                pixels[(size_t)y*(w+2)+x]=v==0?0x80200010:0xff8822ff;
            if(rift_output_toast(g,pixels,w+2,h,0,0)){
                struct rift_toast_part part={1,0,w,h,0,0,0,v==2?.5f:1.f};
                rift_output_toast_parts(g,&part,1);
            }
            free(pixels);
        }
    } else if (!strncmp(line,"feedback-toast-clear",20) && g->output) {
        rift_output_toast(g,NULL,0,0,0,0);
    } else if (!strncmp(line,"reject-present",14)) {
        reject_commit=true; rift_damage_all(g);
    } else if (!strncmp(line,"drop-output",11)) {
        if (g->output) wlr_output_destroy(g->output);
    } else if (sscanf(line,"new-output %u %u",&k,&v)==2 && k>=64 && v>=64 && k<=4096 && v<=2160) {
        if (g->backend && !g->output) wlr_headless_add_output(g->backend,k,v);
    } else if (!strncmp(line,"drop-backend",12)) {
        if (g->backend) wlr_backend_destroy(g->backend);
    } else if (sscanf(line,"active %u",&v)==1) {
        active=v; wl_signal_emit_mutable(&activation,NULL);
    } else if (sscanf(line,"add %u %u",&k,&i)==2 && i<2) attach(g,k,i);
    else if (sscanf(line,"del %u %u",&k,&i)==2 && i<2) detach(k,i);
    printf("ack %s",line); fflush(stdout);
    return 0;
}
bool rift_native_preflight(void) { return true; }
bool rift_native_backends(struct rift_output *g, struct wl_event_loop *l) {
    loop=l;
    g->backend = wlr_headless_backend_create(loop);
    unsigned width=800,height=600;
    const char* size=getenv("RIFT_FIXTURE_OUTPUT");
    if (size && (sscanf(size,"%ux%u",&width,&height)!=2 || width<64 || height<64 ||
        width>4096 || height>2160)) return false;
    if (!g->backend || !wlr_headless_add_output(g->backend,width,height)) return false;
    g->input = wlr_headless_backend_create(loop);
    if (!g->input) return false;
    g->input_added=&g->input->events.new_input; g->input_destroy=&g->input->events.destroy;
    wl_signal_init(&activation); g->activation=&activation;
    return true;
}
bool rift_native_set_mode(struct wlr_output *out, struct wlr_output_state *state) {
    if (!wlr_output_is_headless(out)) return false;
    wlr_output_state_set_custom_mode(state,out->width,out->height,60000);
    return true;
}
bool rift_native_start_input(struct rift_output *g) {
    // Only the private headless fixture offers a visual oracle for the PNG
    // test; no capture interface is added to the compositor executable.
    if (getenv("RIFT_FIXTURE_INSPECT_OUTPUT") &&
        (!wlr_screencopy_manager_v1_create(g->layout->display) ||
         !wlr_xdg_output_manager_v1_create(g->layout->display,g->layout))) return false;
    setvbuf(stdin,NULL,_IONBF,0);
    if (!getenv("RIFT_FIXTURE_NO_KEYBOARD")) attach(g,true,0);
    attach(g,false,0);
    commands=wl_event_loop_add_fd(loop,STDIN_FILENO,WL_EVENT_READABLE,command,g);
    return commands != NULL;
}
bool rift_native_active(const struct rift_output *g) { return !g->native || active; }
bool rift_native_switch_vt(const struct rift_output *g, unsigned vt) {
    (void)g; printf("switch %u\n",vt); fflush(stdout); return true;
}
void rift_native_finish(struct rift_output *g) {
    for (unsigned i=0;i<2;++i) { detach(true,i); detach(false,i); }
    if (commands) wl_event_source_remove(commands);
    if (g->input) wlr_backend_destroy(g->input);
}
