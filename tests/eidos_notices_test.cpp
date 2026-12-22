#include "eidos_notices.hpp"
#include <systemd/sd-bus.h>
#include <wayland-server-core.h>
#include <atomic>
#include <cstdlib>
#include <cassert>
#include <chrono>
#include <iostream>
#include <thread>
#include <memory>
#include <vector>

using namespace std::chrono_literals;
using rift::eidos::Notices;
constexpr const char* name = "org.freedesktop.Notifications";
constexpr const char* path = "/org/freedesktop/Notifications";
struct Seen {
    std::vector<std::pair<std::uint32_t,std::uint32_t>> closed;
    std::uint32_t invoked{};
    std::string action;
};
int closed(sd_bus_message* m,void* data,sd_bus_error*) {
    std::uint32_t id{},reason{};
    assert(sd_bus_message_read(m,"uu",&id,&reason)>0);
    static_cast<Seen*>(data)->closed.emplace_back(id,reason);
    return 0;
}
int invoked(sd_bus_message* m,void* data,sd_bus_error*) {
    auto& seen=*static_cast<Seen*>(data);
    const char* action{};
    assert(sd_bus_message_read(m,"us",&seen.invoked,&action)>0);
    seen.action=action;
    return 0;
}
template<class F> void wait_for(sd_bus* bus,F ready) {
    auto end=std::chrono::steady_clock::now()+2s;
    while (!ready() && std::chrono::steady_clock::now()<end) {
        while(sd_bus_process(bus,nullptr)>0) {}
        std::this_thread::sleep_for(2ms);
    }
    assert(ready());
}
std::uint32_t notify(sd_bus* bus,std::uint32_t replaces,std::int32_t timeout,bool critical=false) {
    sd_bus_message* reply{};
    sd_bus_error error = SD_BUS_ERROR_NULL;
    int r=sd_bus_call_method(bus,name,path,name,"Notify",&error,&reply,"susssasa{sv}i",
        "fixture",replaces,"","summary","body",2,"default","Open",1,"urgency","y",critical?2:1,timeout);
    if (r<0) std::cerr << "Notify: " << (error.message?error.message:"error") << "\n";
    assert(r>=0);
    std::uint32_t id{};
    assert(sd_bus_message_read(reply,"u",&id)>0 && id);
    sd_bus_message_unref(reply); sd_bus_error_free(&error);
    return id;
}
int main() {
    assert(std::getenv("RIFT_ISOLATED_NOTICES_TEST")); // private test bus only
    sd_bus *server{},*client{},*competing{};
    assert(sd_bus_open_user(&server)>=0);
    assert(sd_bus_open_user(&client)>=0);
    assert(sd_bus_open_user(&competing)>=0);
    wl_event_loop* loop=wl_event_loop_create();
    Notices notices, occupied;
    std::atomic<std::size_t> count{};
    std::atomic<std::uint32_t> click{};
    assert(notices.start(server,loop,[&]{count=notices.list().size();}));
    assert(!occupied.start(competing,loop,[]{})); // must not replace active name
    std::jthread worker([&](std::stop_token stop){
        while(!stop.stop_requested()) {
            while(sd_bus_process(server,nullptr)>0) {}
            if(auto id=click.exchange(0)) notices.click(id,"default");
            assert(wl_event_loop_dispatch(loop,5)>=0);
        }
    });
    Seen seen;
    sd_bus_slot *a{}, *b{};
    assert(sd_bus_match_signal(client,&a,name,path,name,"NotificationClosed",closed,&seen)>=0);
    assert(sd_bus_match_signal(client,&b,name,path,name,"ActionInvoked",invoked,&seen)>=0);
    sd_bus_message* reply{};
    assert(sd_bus_call_method(client,name,path,name,"GetCapabilities",nullptr,&reply,"")>=0);
    assert(sd_bus_message_enter_container(reply,'a',"s")>0);
    const char* cap{};
    assert(sd_bus_message_read(reply,"s",&cap)>0 && std::string_view(cap)=="body");
    assert(sd_bus_message_read(reply,"s",&cap)>0 && std::string_view(cap)=="actions");
    assert(sd_bus_message_read(reply,"s",&cap)==0);
    sd_bus_message_unref(reply);
    auto id=notify(client,0,0);
    wait_for(client,[&]{return count==1;});
    assert(notify(client,id,0)==id);
    auto other=notify(competing,id,0);
    assert(other!=id);
    wait_for(client,[&]{return count==2;});
    assert(sd_bus_call_method(competing,name,path,name,"CloseNotification",nullptr,nullptr,"u",id)<0);
    assert(sd_bus_call_method(client,name,path,name,"CloseNotification",nullptr,nullptr,"u",id)>=0);
    wait_for(client,[&]{return count==1 && !seen.closed.empty();});
    assert(seen.closed.back()==std::make_pair(id,3u));
    auto timed=notify(client,0,30);
    wait_for(client,[&]{return seen.closed.back()==std::make_pair(timed,1u);});
    auto persistent=notify(client,0,-1,true);
    click=persistent;
    wait_for(client,[&]{return seen.invoked==persistent && seen.closed.back()==std::make_pair(persistent,2u);});
    assert(seen.action=="default");
    assert(count==1); // only other sender remains
    for(int i=0;i<17;++i) notify(client,0,0);
    wait_for(client,[&]{return count==16 && seen.closed.back().second==4;});
    worker.request_stop(); worker.join();
    notices.stop();
    sd_bus_slot_unref(a); sd_bus_slot_unref(b);
    sd_bus_unref(server); sd_bus_unref(client); sd_bus_unref(competing);
    wl_event_loop_destroy(loop);
    std::cout << "private notification bus: ownership, capabilities, replacement, expiry, action, closure, queue OK\n";
}
