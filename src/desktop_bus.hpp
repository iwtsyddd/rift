#pragma once
#include <chrono>
#include <functional>
#include <systemd/sd-bus.h>
#include <wayland-server-core.h>

namespace rift::eidos {
// Both services share this connection and its fd. No GLib main loop or polling
// thread. The timer handles bus deadlines, queued messages and reconnects.
class DesktopBus {
    using Clock = std::chrono::steady_clock;
    sd_bus* bus_{};
    wl_event_loop* loop_{};
    wl_event_source *fd_{},*timer_{};
    std::function<void(sd_bus*)> changed_;
    Clock::time_point connect_deadline_{};
    int retry_ms_{250};
    bool ready_{},processing_{};
    static int wake_fd(int,uint32_t events,void* data);
    static int wake_timer(void* data);
    void connect();
    void drop();
    void reconnect();
    void dispatch();
public:
    // callback(nullptr) invalidates all previously exported service state.
    bool start(wl_event_loop*,std::function<void(sd_bus*)>);
    void arm();
    void close();
    ~DesktopBus(){close();}
};
}
