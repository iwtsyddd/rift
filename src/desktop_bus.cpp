#include "desktop_bus.hpp"
#include <algorithm>
#include <climits>
#include <cstdint>
#include <cstdlib>
#include <poll.h>
#include <time.h>
#include <utility>

namespace rift::eidos {
bool DesktopBus::start(wl_event_loop* loop,std::function<void(sd_bus*)> changed) {
    close();
    // Do not spawn a private bus or connect a system-wide one by accident.
    const char* address=std::getenv("DBUS_SESSION_BUS_ADDRESS");
    if (!address || !*address || !loop) return false;
    timer_=wl_event_loop_add_timer(loop,wake_timer,this);
    if(!timer_)return false;
    loop_=loop;changed_=std::move(changed);
    connect();
    return true;
}
void DesktopBus::connect() {
    if(!loop_ || bus_)return;
    if(sd_bus_open_user(&bus_)<0){reconnect();return;}
    // Existing service registration calls use the bus default deadline. A
    // newly available but nonresponsive broker must not stall them for 25s.
    sd_bus_set_method_call_timeout(bus_,500'000);
    connect_deadline_=Clock::now()+std::chrono::seconds(2);
    fd_=wl_event_loop_add_fd(loop_,sd_bus_get_fd(bus_),WL_EVENT_READABLE,wake_fd,this);
    if(!fd_){reconnect();return;}
    dispatch(); // Begin asynchronous Hello / authentication, without waiting.
}
void DesktopBus::arm() {
    // Service callbacks can request rearming inside sd_bus_process(). Never
    // destroy their slots or bus object while their callback is still running.
    if(processing_ || !fd_ || !timer_)return;
    int mask=sd_bus_get_events(bus_);
    if(mask<0 || sd_bus_is_open(bus_)<=0){reconnect();return;}
    if(wl_event_source_fd_update(fd_,(mask&POLLIN?WL_EVENT_READABLE:0)|(mask&POLLOUT?WL_EVENT_WRITABLE:0))<0){
        reconnect();return;
    }
    uint64_t deadline=UINT64_MAX; int ms=0;
    if(sd_bus_get_timeout(bus_,&deadline)>=0 && deadline!=UINT64_MAX) {
        timespec t{};clock_gettime(CLOCK_MONOTONIC,&t);
        uint64_t now=uint64_t(t.tv_sec)*1000000+t.tv_nsec/1000;
        ms=deadline<=now?1:int(std::min<uint64_t>(INT_MAX,1+(deadline-now)/1000));
    }
    if(!ready_) {
        const auto left=std::chrono::ceil<std::chrono::milliseconds>(connect_deadline_-Clock::now()).count();
        if(left<=0){reconnect();return;}
        if(!ms || left<ms)ms=int(left);
    }
    wl_event_source_timer_update(timer_,ms);
}
void DesktopBus::dispatch() {
    // Bound a busy sender's turn so input and presentation can still run.
    processing_=true;
    int n=0;
    for(int i=0;i<32;++i) {
        n=sd_bus_process(bus_,nullptr);
        if(n<0 || sd_bus_is_open(bus_)<=0)break;
        if(!ready_ && sd_bus_is_ready(bus_)>0) {
            ready_=true;retry_ms_=250;
            if(changed_)changed_(bus_);
        }
        if(!n)break;
    }
    processing_=false;
    if(n<0 || sd_bus_is_open(bus_)<=0){reconnect();return;}
    arm();
    if(n>0 && fd_)wl_event_source_timer_update(timer_,1);
}
int DesktopBus::wake_fd(int,uint32_t events,void* data) {
    auto& self=*static_cast<DesktopBus*>(data);
    if(events&(WL_EVENT_ERROR|WL_EVENT_HANGUP))self.reconnect();else self.dispatch();
    return 0;
}
int DesktopBus::wake_timer(void* data) {
    auto& self=*static_cast<DesktopBus*>(data);
    if(self.bus_)self.dispatch();else self.connect();
    return 0;
}
void DesktopBus::drop() {
    if(fd_){wl_event_source_remove(fd_);fd_=nullptr;}
    if(bus_) {
        // Close before invalidating services: their stop() can release names,
        // which must not wait on a broker that is gone. Keep the reference
        // until every slot and callback has been removed.
        sd_bus_close(bus_);
        if(std::exchange(ready_,false) && changed_)changed_(nullptr);
        bus_=sd_bus_unref(bus_);
    }
}
void DesktopBus::reconnect() {
    drop();
    if(timer_)wl_event_source_timer_update(timer_,retry_ms_);
    retry_ms_=std::min(8000,retry_ms_*2);
}
void DesktopBus::close() {
    if(timer_){wl_event_source_remove(timer_);timer_=nullptr;}
    loop_=nullptr;
    drop();
    changed_={};retry_ms_=250;
}
}
