#pragma once
#include <functional>
#include <systemd/sd-bus.h>
#include <wayland-server-core.h>

namespace rift::eidos {
// Both services share this connection and its fd. No GLib main loop or polling
// thread. The timer only exists for outstanding bus deadlines/queued messages.
class DesktopBus {
    sd_bus* bus_{};
    wl_event_source *fd_{},*timer_{};
    static int wake_fd(int,uint32_t events,void* data);
    static int wake_timer(void* data);
    void detach();
    void dispatch();
public:
    sd_bus* open(wl_event_loop*);
    void arm();
    void close();
    ~DesktopBus(){close();}
};
}
