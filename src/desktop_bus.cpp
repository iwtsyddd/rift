#include "desktop_bus.hpp"
#include <algorithm>
#include <climits>
#include <cstdint>
#include <cstdlib>
#include <poll.h>
#include <time.h>

namespace rift::eidos {
sd_bus* DesktopBus::open(wl_event_loop* loop) {
    // Do not spawn a private bus or connect a system-wide one by accident.
    const char* address=std::getenv("DBUS_SESSION_BUS_ADDRESS");
    if (!address || !*address || sd_bus_open_user(&bus_)<0) return nullptr;
    fd_=wl_event_loop_add_fd(loop,sd_bus_get_fd(bus_),WL_EVENT_READABLE,wake_fd,this);
    timer_=wl_event_loop_add_timer(loop,wake_timer,this);
    if(!fd_ || !timer_){close();return nullptr;}
    arm();return bus_;
}
void DesktopBus::arm() {
    if(!fd_ || !timer_)return;
    int mask=sd_bus_get_events(bus_);
    if(mask<0){detach();return;}
    wl_event_source_fd_update(fd_,(mask&POLLIN?WL_EVENT_READABLE:0)|(mask&POLLOUT?WL_EVENT_WRITABLE:0));
    uint64_t deadline=UINT64_MAX; int ms=0;
    if(sd_bus_get_timeout(bus_,&deadline)>=0 && deadline!=UINT64_MAX) {
        timespec t{};clock_gettime(CLOCK_MONOTONIC,&t);
        uint64_t now=uint64_t(t.tv_sec)*1000000+t.tv_nsec/1000;
        ms=deadline<=now?1:int(std::min<uint64_t>(INT_MAX,1+(deadline-now)/1000));
    }
    wl_event_source_timer_update(timer_,ms);
}
void DesktopBus::dispatch() {
    // Bound a busy sender's turn so input and presentation can still run.
    for(int i=0;i<32;++i) {
        int n=sd_bus_process(bus_,nullptr);
        if(n<0){detach();return;}
        if(!n){arm();return;}
    }
    arm();if(timer_)wl_event_source_timer_update(timer_,1);
}
int DesktopBus::wake_fd(int,uint32_t events,void* data) {
    auto& self=*static_cast<DesktopBus*>(data);
    if(events&(WL_EVENT_ERROR|WL_EVENT_HANGUP))self.detach();else self.dispatch();
    return 0;
}
int DesktopBus::wake_timer(void* data){static_cast<DesktopBus*>(data)->dispatch();return 0;}
void DesktopBus::detach() {
    if(fd_){wl_event_source_remove(fd_);fd_=nullptr;}
    if(timer_){wl_event_source_remove(timer_);timer_=nullptr;}
}
void DesktopBus::close() {
    detach();
    bus_=sd_bus_close_unref(bus_);
}
}
