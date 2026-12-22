#include "eidos_tray.hpp"
#include <cairo.h>
#include <cassert>
#include <chrono>
#include <cstring>
#include <thread>

using namespace rift::eidos;
constexpr const char* watcher="org.kde.StatusNotifierWatcher";
constexpr const char* item="org.kde.StatusNotifierItem";
constexpr const char* path="/StatusNotifierItem";
struct App { const char* status="Active"; int activated{}, context{}, chosen{}; bool has_menu{}; };
static int status(sd_bus*,const char*,const char*,const char*,sd_bus_message* reply,void* data,sd_bus_error*) {
    return sd_bus_message_append(reply,"s",static_cast<App*>(data)->status);
}
static int pix(sd_bus*,const char*,const char*,const char*,sd_bus_message* reply,void*,sd_bus_error*) {
    const unsigned char pixels[]={128,255,0,0};
    int r=sd_bus_message_open_container(reply,'a',"(iiay)");
    if(r>=0)r=sd_bus_message_open_container(reply,'r',"iiay");
    if(r>=0)r=sd_bus_message_append(reply,"ii",1,1);
    if(r>=0)r=sd_bus_message_append_array(reply,'y',pixels,sizeof pixels);
    if(r>=0)r=sd_bus_message_close_container(reply);
    if(r>=0)r=sd_bus_message_close_container(reply);
    return r;
}
static int action(sd_bus_message* m,void* data,sd_bus_error*) {
    auto& a=*static_cast<App*>(data);
    int x{},y{};
    assert(sd_bus_message_read(m,"ii",&x,&y)>0 && x==10&&y==20);
    if(std::strcmp(sd_bus_message_get_member(m),"Activate")==0)++a.activated;else ++a.context;
    return sd_bus_reply_method_return(m,"");
}
static int menu_prop(sd_bus*,const char*,const char*,const char*,sd_bus_message* reply,void* data,sd_bus_error*) {
    return sd_bus_message_append(reply,"o",static_cast<App*>(data)->has_menu?"/Menu":"/NO_DBUSMENU");
}
static int layout(sd_bus_message* request,void*,sd_bus_error*) {
    int32_t root{},depth{};
    assert(sd_bus_message_read(request,"ii",&root,&depth)>0&&root==0&&depth==1);
    assert(sd_bus_message_skip(request,"as")>=0);
    sd_bus_message* m{};
    assert(sd_bus_message_new_method_return(request,&m)>=0);
    assert(sd_bus_message_append(m,"u",uint32_t(1))>=0);
    assert(sd_bus_message_open_container(m,'r',"ia{sv}av")>=0);
    assert(sd_bus_message_append(m,"i",int32_t(0))>=0);
    assert(sd_bus_message_open_container(m,'a',"{sv}")>=0);
    assert(sd_bus_message_close_container(m)>=0);
    assert(sd_bus_message_open_container(m,'a',"v")>=0);
    for(int id:{1,4,2,3}){
        assert(sd_bus_message_open_container(m,'v',"(ia{sv}av)")>=0);
        assert(sd_bus_message_open_container(m,'r',"ia{sv}av")>=0);
        assert(sd_bus_message_append(m,"i",id)>=0);
        assert(sd_bus_message_open_container(m,'a',"{sv}")>=0);
        if(id==4)assert(sd_bus_message_append(m,"{sv}","type","s","separator")>=0);
        else assert(sd_bus_message_append(m,"{sv}","label","s",id==1?"_Open":id==2?"Disabled":"Hidden")>=0);
        assert(sd_bus_message_append(m,"{sv}","enabled","b",id!=2)>=0);
        assert(sd_bus_message_append(m,"{sv}","visible","b",id!=3)>=0);
        assert(sd_bus_message_close_container(m)>=0);
        assert(sd_bus_message_open_container(m,'a',"v")>=0);
        assert(sd_bus_message_close_container(m)>=0);
        assert(sd_bus_message_close_container(m)>=0);
        assert(sd_bus_message_close_container(m)>=0);
    }
    assert(sd_bus_message_close_container(m)>=0);
    assert(sd_bus_message_close_container(m)>=0);
    auto r=sd_bus_send(nullptr,m,nullptr);sd_bus_message_unref(m);return r;
}
static int event(sd_bus_message* m,void* data,sd_bus_error*) {
    int32_t id{},payload{};uint32_t timestamp{};const char* command{};
    assert(sd_bus_message_read(m,"isvu",&id,&command,"i",&payload,&timestamp)>0);
    assert(id==1&&std::strcmp(command,"clicked")==0);
    ++static_cast<App*>(data)->chosen;
    return sd_bus_reply_method_return(m,"");
}
static void pump(sd_bus* a,sd_bus* b,sd_bus* c=nullptr) {
    for(int i=0;i<100;++i){
        for(auto* bus:{a,b,c})if(bus)while(sd_bus_process(bus,nullptr)>0){}
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
}
static void reg(sd_bus* bus,const char* name) {
    sd_bus_message* m{};
    assert(sd_bus_message_new_method_call(bus,&m,watcher,"/StatusNotifierWatcher",watcher,"RegisterStatusNotifierItem")>=0);
    assert(sd_bus_message_append(m,"s",name)>=0);
    assert(sd_bus_message_set_expect_reply(m,0)>=0);
    assert(sd_bus_send(bus,m,nullptr)>=0);
    sd_bus_message_unref(m);
}
int main() {
    // Must run under dbus-run-session, never on an actual desktop.
    assert(std::getenv("RIFT_ISOLATED_TRAY_TEST"));
    sd_bus *server{},*client{},*second{};
    assert(sd_bus_open_user(&server)>=0&&sd_bus_open_user(&client)>=0&&sd_bus_open_user(&second)>=0);
    Tray tray,mirror;
    int changes=0;
    assert(tray.start(server,[&]{++changes;}));
    App app;
    static const sd_bus_vtable vtable[]={
        SD_BUS_VTABLE_START(0),
        SD_BUS_PROPERTY("Status","s",status,0,SD_BUS_VTABLE_PROPERTY_EMITS_CHANGE),
        SD_BUS_PROPERTY("IconPixmap","a(iiay)",pix,0,SD_BUS_VTABLE_PROPERTY_EMITS_CHANGE),
        SD_BUS_PROPERTY("Menu","o",menu_prop,0,SD_BUS_VTABLE_PROPERTY_EMITS_CHANGE),
        SD_BUS_METHOD("Activate","ii","",action,SD_BUS_VTABLE_UNPRIVILEGED),
        SD_BUS_METHOD("ContextMenu","ii","",action,SD_BUS_VTABLE_UNPRIVILEGED),
        SD_BUS_SIGNAL("NewStatus","s",0),
        SD_BUS_VTABLE_END
    };
    static const sd_bus_vtable menu_vtable[]={
        SD_BUS_VTABLE_START(0),
        SD_BUS_METHOD("GetLayout","iias","u(ia{sv}av)",layout,SD_BUS_VTABLE_UNPRIVILEGED),
        SD_BUS_METHOD("Event","isvu","",event,SD_BUS_VTABLE_UNPRIVILEGED),
        SD_BUS_VTABLE_END
    };
    sd_bus_slot* slot{};sd_bus_slot* menu_slot{};
    assert(sd_bus_add_object_vtable(client,&menu_slot,"/Menu","com.canonical.dbusmenu",menu_vtable,&app)>=0);
    assert(sd_bus_add_object_vtable(client,&slot,path,item,vtable,&app)>=0);
    assert(sd_bus_request_name(client,"org.test.RiftTrayFixture",0)>0);
    // Name supplied by untrusted client must be owned by that sender.
    reg(second,"org.test.RiftTrayFixture");pump(server,client,second);
    assert(tray.widgets().empty());
    reg(client,path);pump(server,client,second);
    assert(tray.widgets().size()==1&&changes>0);
    const auto id=tray.widgets()[0].tray_id;
    assert(tray.widgets()[0].image);
    cairo_surface_flush(tray.widgets()[0].image.get());
    uint32_t argb{};
    auto* bytes=cairo_image_surface_get_data(tray.widgets()[0].image.get());
    const auto stride=cairo_image_surface_get_stride(tray.widgets()[0].image.get());
    std::memcpy(&argb,bytes+15*stride+15*4,4);
    assert((argb>>24)>=110&&(argb>>24)<=128&&((argb>>16)&255)==(argb>>24)&&(argb&65535)==0);
    tray.click(id,false,10,20);tray.click(id,true,10,20);pump(server,client,second);
    assert(app.activated==1&&app.context==1);
    app.has_menu=true;
    assert(sd_bus_emit_properties_changed(client,path,item,"Menu",nullptr)>=0);
    pump(server,client,second);
    tray.click(id,true,10,20);pump(server,client,second);
    assert(tray.menu().size()==3&&tray.menu()[0].label=="Open"&&tray.menu()[0].enabled&&tray.menu()[1].separator&&!tray.menu()[1].enabled&&!tray.menu()[2].enabled);
    tray.choose(4);pump(server,client,second);assert(app.chosen==0);
    tray.choose(2);pump(server,client,second);assert(app.chosen==0);
    tray.choose(1);pump(server,client,second);assert(app.chosen==1&&tray.menu().empty());
    // Existing watcher must remain on the first connection; second host imports items.
    assert(mirror.start(second,[]{}));pump(server,client,second);
    assert(mirror.widgets().size()==1);
    app.status="Passive";assert(sd_bus_emit_signal(client,path,item,"NewStatus","s",app.status)>=0);
    pump(server,client,second);assert(tray.widgets().empty()&&mirror.widgets().empty());
    app.status="Active";assert(sd_bus_emit_signal(client,path,item,"NewStatus","s",app.status)>=0);
    pump(server,client,second);assert(tray.widgets().size()==1&&mirror.widgets().size()==1);
    // A released watcher name is reclaimed without replacing a live owner.
    tray.stop();pump(server,client,second);
    // App must re-register, just as on any watcher appearance.
    reg(client,"org.test.RiftTrayFixture");pump(server,client,second);
    assert(mirror.widgets().size()==1);
    sd_bus_slot_unref(slot);sd_bus_slot_unref(menu_slot);sd_bus_flush_close_unref(client);client=nullptr;
    pump(server,second);assert(tray.widgets().empty()&&mirror.widgets().empty());
    mirror.stop();sd_bus_flush_close_unref(second);sd_bus_flush_close_unref(server);
}
