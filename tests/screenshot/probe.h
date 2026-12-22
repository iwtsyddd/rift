// Included only in the screenshot test's private client.
static struct wl_data_device_manager *manager;
static struct wl_data_device *device;
static struct wl_data_offer *selection;
static uint32_t clip_serial;
static int holding = -1;
static void color_frame(void *data,struct wl_callback *cb,uint32_t msec) {
    (void)data;(void)msec;
    wl_callback_destroy(cb);
    puts("COLOR FRAME DONE");
}
static const struct wl_callback_listener color_listener={.done=color_frame};
static void mime(void *data, struct wl_data_offer *o, const char *type) { printf("MIME %s\n",type); }
static const struct wl_data_offer_listener types = {.offer = mime};
static void offer(void *data, struct wl_data_device *dev, struct wl_data_offer *o) {
    wl_data_offer_add_listener(o,&types,NULL);
}
static void selected(void *data, struct wl_data_device *dev, struct wl_data_offer *o) {
    if (selection) wl_data_offer_destroy(selection);
    selection=o; printf("SELECTION %d\n",o!=NULL);
}
static const struct wl_data_device_listener offers={.data_offer=offer,.selection=selected};
static void output_mode(void *data, struct wl_output *out, uint32_t flags, int32_t w, int32_t h, int32_t rate) {
    if(flags&WL_OUTPUT_MODE_CURRENT) printf("OUTPUT %dx%d\n",w,h);
}
static void geom(void *d,struct wl_output *o,int32_t x,int32_t y,int32_t w,int32_t h,int32_t sub,const char *make,const char *model,int32_t trans) {}
static const struct wl_output_listener modes={.geometry=geom,.mode=output_mode};
static void from_client(void *data,struct wl_data_source *src,const char *mime,int32_t fd) {
    write(fd,"local",5);close(fd);
}
static void canceled(void *data,struct wl_data_source *src) { wl_data_source_destroy(src); puts("TEXT CANCELED"); }
static const struct wl_data_source_listener text_impl={.send=from_client,.cancelled=canceled};
static void request_offer(void) {
    assert(selection && holding<0);
    int fds[2]; assert(!pipe(fds)); holding=fds[0]; fcntl(holding,F_SETPIPE_SZ,4096);
    wl_data_offer_receive(selection,"image/png",fds[1]); close(fds[1]); wl_display_flush(d);
}
static void drain_offer(void) {
    assert(holding>=0);
    FILE *f=fopen(getenv("RIFT_QA_DUMP"),"wb");assert(f);
    unsigned char chunk[1024];ssize_t n;
    while ((n=read(holding,chunk,sizeof(chunk)))>0) assert(fwrite(chunk,1,n,f)==(size_t)n);
    assert(n==0); fclose(f); close(holding); holding=-1; puts("DUMP DONE");
}
static void clip_command(const char *cmd) {
    if (!strcmp(cmd,"text\n")) {
        assert(clip_serial);
        struct wl_data_source *s=wl_data_device_manager_create_data_source(manager);
        wl_data_source_add_listener(s,&text_impl,NULL); wl_data_source_offer(s,"text/plain");
        wl_data_device_set_selection(device,s,clip_serial);
    } else if (!strcmp(cmd,"file-fd\n")) {
        int fd=open(getenv("RIFT_QA_DUMP"),O_CREAT|O_TRUNC|O_WRONLY,0600);assert(fd>=0);
        wl_data_offer_receive(selection,"image/png",fd);close(fd);wl_display_flush(d);puts("FILE FD");
    } else if (!strcmp(cmd,"hold\n")) { request_offer(); puts("HOLD"); }
    else if (!strcmp(cmd,"drain\n")) drain_offer();
    else if (!strcmp(cmd,"dump\n")) { request_offer(); drain_offer(); }
    else if (!strcmp(cmd,"abandon\n")) { request_offer();close(holding);holding=-1; }
}
