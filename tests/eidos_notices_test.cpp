#include "eidos_notices.hpp"
#include <systemd/sd-bus.h>
#include <wayland-server-core.h>
#include <atomic>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <source_location>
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
template<class F> void wait_for(sd_bus* bus,F ready,std::source_location l=std::source_location::current()) {
    auto end=std::chrono::steady_clock::now()+2s;
    while (!ready() && std::chrono::steady_clock::now()<end) {
        while(sd_bus_process(bus,nullptr)>0) {}
        std::this_thread::sleep_for(2ms);
    }
    if(!ready())std::cerr<<"wait failed at line "<<l.line()<<"\n";
    assert(ready());
}
std::uint32_t notify(sd_bus* bus,std::uint32_t replaces,std::int32_t timeout,int urgency=1) {
    sd_bus_message* reply{};
    sd_bus_error error = SD_BUS_ERROR_NULL;
    int r=sd_bus_call_method(bus,name,path,name,"Notify",&error,&reply,"susssasa{sv}i",
        "fixture",replaces,"","summary","body",2,"default","Open",1,"urgency","y",urgency,timeout);
    if (r<0) std::cerr << "Notify: " << (error.message?error.message:"error") << "\n";
    assert(r>=0);
    std::uint32_t id{};
    assert(sd_bus_message_read(reply,"u",&id)>0 && id);
    sd_bus_message_unref(reply); sd_bus_error_free(&error);
    return id;
}
std::uint32_t icon_notice(sd_bus* bus,const char* icon,const char* desktop,bool image,bool malformed=false) {
    sd_bus_message *m{},*reply{};
    assert(sd_bus_message_new_method_call(bus,&m,name,path,name,"Notify")>=0);
    assert(sd_bus_message_append(m,"susssas","fixture",0,icon,"summary","body",0)>=0);
    assert(sd_bus_message_open_container(m,'a',"{sv}")>=0);
    assert(sd_bus_message_open_container(m,'e',"sv")>=0);
    assert(sd_bus_message_append(m,"sv","desktop-entry","s",desktop)>=0);
    assert(sd_bus_message_close_container(m)>=0);
    if(image){
        const unsigned char rgb[]={200,100,50,128};
        assert(sd_bus_message_open_container(m,'e',"sv")>=0);
        assert(sd_bus_message_append(m,"s","image-data")>=0);
        assert(sd_bus_message_open_container(m,'v',"(iiibiiay)")>=0);
        assert(sd_bus_message_open_container(m,'r',"iiibiiay")>=0);
        assert(sd_bus_message_append(m,"iiibii",1,1,malformed?3:4,1,8,4)>=0);
        assert(sd_bus_message_append_array(m,'y',rgb,sizeof(rgb))>=0);
        assert(sd_bus_message_close_container(m)>=0);
        assert(sd_bus_message_close_container(m)>=0);
        assert(sd_bus_message_close_container(m)>=0);
    }
    assert(sd_bus_message_close_container(m)>=0);
    assert(sd_bus_message_append(m,"i",0)>=0);
    assert(sd_bus_call(bus,m,0,nullptr,&reply)>=0);
    uint32_t id{};assert(sd_bus_message_read(reply,"u",&id)>0);
    sd_bus_message_unref(reply);sd_bus_message_unref(m);return id;
}
int main() {
    assert(std::getenv("RIFT_ISOLATED_NOTICES_TEST")); // private test bus only
    namespace fs=std::filesystem;
    char tmp[]="/tmp/rift-notice-icons-XXXXXX";
    assert(mkdtemp(tmp));const fs::path data(tmp);
    assert(setenv("XDG_DATA_HOME",tmp,1)==0);
    assert(setenv("XDG_DATA_DIRS","/nonexistent-rift",1)==0);
    fs::create_directories(data/"applications");fs::create_directories(data/"pixmaps");
    { std::ofstream out(data/"applications/org.test.App.desktop");out<<"[Desktop Entry]\nIcon=fixture-icon\n"; }
    auto* surface=cairo_image_surface_create(CAIRO_FORMAT_ARGB32,16,16);
    auto* cr=cairo_create(surface);cairo_set_source_rgb(cr,0,1,0);cairo_paint(cr);
    cairo_destroy(cr);assert(cairo_surface_write_to_png(surface,(data/"pixmaps/fixture-icon.png").c_str())==0);
    cairo_surface_destroy(surface);
    sd_bus *server{},*client{},*competing{};
    assert(sd_bus_open_user(&server)>=0);
    assert(sd_bus_open_user(&client)>=0);
    assert(sd_bus_open_user(&competing)>=0);
    wl_event_loop* loop=wl_event_loop_create();
    Notices notices, occupied;
    std::atomic<std::size_t> count{};
    std::atomic<std::uint32_t> click{};
    std::atomic<uint32_t> pixel{};
    std::atomic<int> urgency{};
    notices.set_defaults(45,5000,0);
    assert(notices.start(server,loop,[&]{
        if(!notices.list().empty()){
            const auto& last=notices.list().back();urgency=last.urgency;
            uint32_t p{};
            if(last.image){
                cairo_surface_flush(last.image.get());
                auto* d=cairo_image_surface_get_data(last.image.get());
                const int w=cairo_image_surface_get_width(last.image.get()), h=cairo_image_surface_get_height(last.image.get());
                std::memcpy(&p,d+(h/2)*cairo_image_surface_get_stride(last.image.get())+(w/2)*4,4);
            }
            pixel=p;
        }
        count=notices.list().size();
    }));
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
    assert(sd_bus_message_read(reply,"s",&cap)>0 && std::string_view(cap)=="icon-static");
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
    auto low=notify(client,0,-1,0);
    wait_for(client,[&]{return seen.closed.back()==std::make_pair(low,1u);});
    auto png=icon_notice(client,"fixture-icon","",false);
    wait_for(client,[&]{return pixel==0xff00ff00;});
    auto rgba=icon_notice(client,"fixture-icon","",true);
    wait_for(client,[&]{return pixel==0x80643219;});
    auto desk=icon_notice(client,"/etc/shadow","org.test.App",true,true);
    wait_for(client,[&]{return pixel==0xff00ff00;});
    auto invalid=icon_notice(client,"/etc/shadow","../../etc/shadow",false);
    wait_for(client,[&]{return pixel==0;});
    for(auto shown:{png,rgba,desk,invalid})
        assert(sd_bus_call_method(client,name,path,name,"CloseNotification",nullptr,nullptr,"u",shown)>=0);
    wait_for(client,[&]{return count==1;});
    auto persistent=notify(client,0,-1,2);
    wait_for(client,[&]{return urgency==2;});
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
    fs::remove_all(data);
    std::cout << "private notification bus: icons, urgency defaults, ownership, capabilities, replacement, expiry, action, closure, queue OK\n";
}
