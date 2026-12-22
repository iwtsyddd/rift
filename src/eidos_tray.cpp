#include "eidos_tray.hpp"
#include "launcher_icons.hpp"
#include <algorithm>
#include <array>
#include <cerrno>
#include <cstring>
#include <map>
#include <set>
#include <utility>
#include <unistd.h>
#include <glib.h>

namespace rift::eidos {
namespace {
constexpr char watcher[] = "org.kde.StatusNotifierWatcher";
constexpr char watcher_path[] = "/StatusNotifierWatcher";
constexpr char item_iface[] = "org.kde.StatusNotifierItem";
constexpr char menu_iface[] = "com.canonical.dbusmenu";
constexpr char properties[] = "org.freedesktop.DBus.Properties";
constexpr std::size_t max_items = 32;
constexpr uint64_t timeout_us = 2'000'000;
using Message = std::unique_ptr<sd_bus_message, decltype(&sd_bus_message_unref)>;

std::string owner(sd_bus* bus, const char* name) {
    if (!name || !sd_bus_service_name_is_valid(name)) return {};
    if (*name == ':') return name;
    sd_bus_creds* creds{};
    if (sd_bus_get_name_creds(bus, name, SD_BUS_CREDS_UNIQUE_NAME, &creds) < 0) return {};
    const char* value{};
    std::string result;
    if (sd_bus_creds_get_unique_name(creds,&value) >= 0 && value) result=value;
    sd_bus_creds_unref(creds);
    return result;
}

std::string safe_name(const char* name) {
    if (!name || std::strlen(name)>256) return {};
    const std::string_view s(name);
    if (!std::ranges::all_of(s,[](unsigned char c){
        return (c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='.'||c=='_'||c=='-';
    })) return {};
    return name;
}

AppIcon pixmap(sd_bus_message* m) {
    if (sd_bus_message_enter_container(m,'a',"(iiay)")<0) return {};
    AppIcon best;
    int score=10000;
    unsigned count=0;
    while (sd_bus_message_enter_container(m,'r',"iiay")>0) {
        int32_t w{},h{};
        const void* bytes{};
        std::size_t size{};
        if (sd_bus_message_read(m,"ii",&w,&h)<0 ||
            sd_bus_message_read_array(m,'y',&bytes,&size)<0) return {};
        if (++count<=16 && w>0 && h>0 && w<=256 && h<=256 &&
            size==std::size_t(w)*h*4 && bytes) {
            const int next_score=std::abs(std::max(w,h)-32);
            if (next_score<score) {
                auto source=AppIcon(cairo_image_surface_create(CAIRO_FORMAT_ARGB32,w,h),cairo_surface_destroy);
                auto target=AppIcon(cairo_image_surface_create(CAIRO_FORMAT_ARGB32,32,32),cairo_surface_destroy);
                if(cairo_surface_status(source.get())==CAIRO_STATUS_SUCCESS &&
                   cairo_surface_status(target.get())==CAIRO_STATUS_SUCCESS) {
                    const auto* src=static_cast<const unsigned char*>(bytes);
                    auto* dst=cairo_image_surface_get_data(source.get());
                    const auto stride=cairo_image_surface_get_stride(source.get());
                    for(int y=0;y<h;++y) for(int x=0;x<w;++x) {
                        auto a=*src++;
                        auto channel=[&](){return (uint32_t(*src++)*a+127)/255;};
                        auto r=channel(),g=channel(),b=channel();
                        uint32_t argb=(uint32_t(a)<<24)|(r<<16)|(g<<8)|b;
                        std::memcpy(dst+y*stride+x*4,&argb,4);
                    }
                    cairo_surface_mark_dirty(source.get());
                    auto cr=cairo_create(target.get());
                    const double scale=32./std::max(w,h);
                    cairo_translate(cr,(32-w*scale)/2,(32-h*scale)/2);
                    cairo_scale(cr,scale,scale);
                    cairo_set_source_surface(cr,source.get(),0,0);
                    cairo_paint(cr);
                    cairo_destroy(cr);
                    best=std::move(target);score=next_score;
                }
            }
        }
        if(sd_bus_message_exit_container(m)<0) return {};
    }
    if(sd_bus_message_exit_container(m)<0) return {};
    return best;
}
}

struct Tray::State {
    struct Item {
        State* state{};
        std::string id, service, path, unique;
        bool dirty{}, active{}, menu{};
        std::string name, status, menu_path;
        AppIcon image;
        sd_bus_slot* request{};
        ~Item(){sd_bus_slot_unref(request);}
    };
    sd_bus* bus{};
    std::function<void()> changed;
    std::vector<files::Root> roots;
    std::string unique, host_name, watcher_owner;
    std::map<std::string,std::unique_ptr<Item>> items;
    std::set<std::string> hosts;
    std::vector<Widget> display;
    std::vector<sd_bus_slot*> slots;
    sd_bus_slot* list_slot{};
    sd_bus_slot* menu_slot{};
    std::string menu_id, menu_owner, menu_path;
    std::vector<MenuEntry> menu_entries;
    bool owns{};
    ~State(){
        items.clear();
        sd_bus_slot_unref(menu_slot);
        sd_bus_slot_unref(list_slot);
        for(auto* slot:slots)sd_bus_slot_unref(slot);
        if(owns)sd_bus_release_name(bus,watcher);
        if(!host_name.empty())sd_bus_release_name(bus,host_name.c_str());
    }
    void publish() {
        std::vector<Widget> next;
        for(auto& [id,it]:items) {
            if(!it->active||it->status=="Passive")continue;
            Widget widget;
            widget.icon=it->image?"":"●";
            widget.state=it->status=="NeedsAttention"?Signal::Off:Signal::On;
            widget.image=it->image;
            widget.tray_id=id;
            next.push_back(std::move(widget));
        }
        if(next!=display){display=std::move(next);if(changed)changed();}
    }
    void property_change(const char* key) {
        if(owns)sd_bus_emit_properties_changed(bus,watcher_path,watcher,key,nullptr);
    }
    static int get_items(sd_bus*,const char*,const char*,const char*,sd_bus_message* reply,void* data,sd_bus_error*) {
        auto& self=*static_cast<State*>(data);
        int r=sd_bus_message_open_container(reply,'a',"s");
        if(r<0)return r;
        for(auto& [id,it]:self.items)if((r=sd_bus_message_append(reply,"s",id.c_str()))<0)return r;
        return sd_bus_message_close_container(reply);
    }
    static int get_host(sd_bus*,const char*,const char*,const char*,sd_bus_message* reply,void*,sd_bus_error*) {
        return sd_bus_message_append(reply,"b",1); // Rift itself is the host.
    }
    static int get_version(sd_bus*,const char*,const char*,const char*,sd_bus_message* reply,void*,sd_bus_error*) {
        return sd_bus_message_append(reply,"i",0);
    }
    static int register_item(sd_bus_message* m,void* data,sd_bus_error* error) {
        auto& self=*static_cast<State*>(data);
        const char* arg{};
        if(!self.owns||sd_bus_message_read(m,"s",&arg)<=0||!arg||std::strlen(arg)>1024)
            return sd_bus_error_set_const(error,SD_BUS_ERROR_INVALID_ARGS,"Invalid item");
        std::string id,arg_owner;
        auto sender=sd_bus_message_get_sender(m);
        if(*arg=='/') {
            if(!sd_bus_object_path_is_valid(arg))return sd_bus_error_set_const(error,SD_BUS_ERROR_INVALID_ARGS,"Invalid object path");
            id=std::string(sender)+arg;
        } else {
            arg_owner=owner(self.bus,arg);
            if(arg_owner!=sender)return sd_bus_error_set_const(error,SD_BUS_ERROR_ACCESS_DENIED,"Item name not owned by sender");
            id=std::string(arg)+"/StatusNotifierItem";
        }
        if(!self.items.contains(id)&&self.items.size()>=max_items)
            return sd_bus_error_set_const(error,SD_BUS_ERROR_LIMITS_EXCEEDED,"Tray is full");
        if(self.add(id,sender)) {
            sd_bus_emit_signal(self.bus,watcher_path,watcher,"StatusNotifierItemRegistered","s",id.c_str());
            self.property_change("RegisteredStatusNotifierItems");
        }
        return sd_bus_reply_method_return(m,"");
    }
    static int register_host(sd_bus_message* m,void* data,sd_bus_error* error) {
        auto& self=*static_cast<State*>(data);
        const char* arg{};
        if(!self.owns||sd_bus_message_read(m,"s",&arg)<=0||owner(self.bus,arg)!=sd_bus_message_get_sender(m))
            return sd_bus_error_set_const(error,SD_BUS_ERROR_ACCESS_DENIED,"Host name not owned by sender");
        if(self.hosts.size()<max_items&&self.hosts.insert(arg).second)
            sd_bus_emit_signal(self.bus,watcher_path,watcher,"StatusNotifierHostRegistered","");
        return sd_bus_reply_method_return(m,"");
    }
    bool add(const std::string& id,std::string trusted_owner={}) {
        if(id.empty()||id.size()>1024||items.contains(id)||items.size()>=max_items)return false;
        const auto slash=id.find('/');
        const auto service=id.substr(0,slash);
        const auto path=slash==id.npos?"/StatusNotifierItem":id.substr(slash);
        if(!sd_bus_service_name_is_valid(service.c_str())||!sd_bus_object_path_is_valid(path.c_str()))return false;
        if(trusted_owner.empty())trusted_owner=owner(bus,service.c_str());
        if(trusted_owner.empty())return false;
        auto it=std::make_unique<Item>();
        it->state=this;it->id=id;it->service=service;it->path=path;it->unique=std::move(trusted_owner);
        auto* raw=it.get();items.emplace(id,std::move(it));refresh(*raw);return true;
    }
    void remove(const std::string& id) {
        if(!items.erase(id))return;
        if(menu_id==id)close_menu();
        if(owns){
            sd_bus_emit_signal(bus,watcher_path,watcher,"StatusNotifierItemUnregistered","s",id.c_str());
            property_change("RegisteredStatusNotifierItems");
        }
        publish();
    }
    static int item_reply(sd_bus_message* m,void* data,sd_bus_error*) {
        auto& it=*static_cast<Item*>(data);
        it.request=sd_bus_slot_unref(it.request);
        auto& self=*it.state;
        std::string name,attention,status,menu_path;
        bool menu=false;
        AppIcon image,att_image;
        if(sd_bus_message_is_method_error(m,nullptr)<=0 &&
            sd_bus_message_enter_container(m,'a',"{sv}")>0) {
            while(sd_bus_message_enter_container(m,'e',"sv")>0) {
                const char* key{};char type{};const char* sig{};
                if(sd_bus_message_read(m,"s",&key)<=0||sd_bus_message_peek_type(m,&type,&sig)<=0)break;
                std::string prop(key);
                if((prop=="IconName"||prop=="AttentionIconName"||prop=="Status") && std::strcmp(sig,"s")==0) {
                    const char* value{};
                    if(sd_bus_message_read(m,"v","s",&value)<0)break;
                    if(prop=="IconName")name=safe_name(value);
                    else if(prop=="AttentionIconName")attention=safe_name(value);
                    else if(value&&std::strlen(value)<=32)status=value;
                } else if((prop=="IconPixmap"||prop=="AttentionIconPixmap")&&std::strcmp(sig,"a(iiay)")==0) {
                    if(sd_bus_message_enter_container(m,'v',"a(iiay)")<=0)break;
                    auto candidate=pixmap(m);
                    if(prop=="IconPixmap")image=std::move(candidate);else att_image=std::move(candidate);
                    if(sd_bus_message_exit_container(m)<0)break;
                } else if(prop=="Menu"&&std::strcmp(sig,"o")==0) {
                    const char* value{};
                    if(sd_bus_message_read(m,"v","o",&value)<0)break;
                    if(value&&std::strlen(value)<=512&&std::strcmp(value,"/NO_DBUSMENU")!=0&&
                       std::strcmp(value,"/")!=0&&sd_bus_object_path_is_valid(value)) menu_path=value;
                } else if(prop=="ItemIsMenu"&&std::strcmp(sig,"b")==0) {
                    int value{};if(sd_bus_message_read(m,"v","b",&value)<0)break;menu=value;
                } else if(sd_bus_message_skip(m,"v")<0)break;
                if(sd_bus_message_exit_container(m)<0)break;
            }
            if(status=="NeedsAttention"&&(!attention.empty()||att_image)) {
                name=std::move(attention);image=std::move(att_image);
            }
            if(!image&&!name.empty()){
                if(name==it.name)image=it.image;
                else image=load_app_icon(name,self.roots);
            }
            if(self.menu_id==it.id&&(it.menu_path!=menu_path||status=="Passive"))self.close_menu();
            it.name=std::move(name);it.status=std::move(status);it.menu=menu;it.menu_path=std::move(menu_path);
            it.image=std::move(image);it.active=true;
            self.publish();
        }
        if(std::exchange(it.dirty,false))self.refresh(it);
        return 0;
    }
    void refresh(Item& it) {
        if(it.request){it.dirty=true;return;}
        sd_bus_message* raw{};
        if(sd_bus_message_new_method_call(bus,&raw,it.unique.c_str(),it.path.c_str(),properties,"GetAll")<0)return;
        Message m(raw,sd_bus_message_unref);
        if(sd_bus_message_append(raw,"s",item_iface)<0)return;
        sd_bus_call_async(bus,&it.request,raw,item_reply,&it,timeout_us);
    }
    static int item_signal(sd_bus_message* m,void* data,sd_bus_error*) {
        auto& self=*static_cast<State*>(data);
        auto sender=sd_bus_message_get_sender(m);
        auto path=sd_bus_message_get_path(m);
        auto iface=sd_bus_message_get_interface(m);
        auto member=sd_bus_message_get_member(m);
        if(!sender||!path||!iface||!member)return 0;
        if(std::strcmp(iface,properties)==0) {
            const char* name{};
            if(std::strcmp(member,"PropertiesChanged")!=0||sd_bus_message_read(m,"s",&name)<=0||
                std::strcmp(name,item_iface)!=0)return 0;
        } else if(std::strcmp(member,"NewIcon")!=0&&std::strcmp(member,"NewStatus")!=0&&
                  std::strcmp(member,"NewAttentionIcon")!=0&&std::strcmp(member,"NewTitle")!=0&&
                  std::strcmp(member,"NewOverlayIcon")!=0) return 0;
        for(auto& [id,it]:self.items)if(it->unique==sender&&it->path==path)self.refresh(*it);
        return 0;
    }
    static int list_reply(sd_bus_message* m,void* data,sd_bus_error*) {
        auto& self=*static_cast<State*>(data);
        self.list_slot=sd_bus_slot_unref(self.list_slot);
        if(sd_bus_message_is_method_error(m,nullptr)>0||
            sd_bus_message_enter_container(m,'v',"as")<=0||sd_bus_message_enter_container(m,'a',"s")<=0)return 0;
        const char* id{};
        while(sd_bus_message_read(m,"s",&id)>0)self.add(id);
        return 0;
    }
    void external() {
        if(watcher_owner.empty())return;
        sd_bus_message* raw{};
        if(sd_bus_message_new_method_call(bus,&raw,watcher_owner.c_str(),watcher_path,watcher,
                                          "RegisterStatusNotifierHost")>=0){
            Message m(raw,sd_bus_message_unref);
            if(sd_bus_message_append(raw,"s",host_name.empty()?unique.c_str():host_name.c_str())>=0){sd_bus_message_set_expect_reply(raw,0);sd_bus_send(bus,raw,nullptr);}
        }
        if(sd_bus_message_new_method_call(bus,&raw,watcher_owner.c_str(),watcher_path,properties,"Get")>=0){
            Message m(raw,sd_bus_message_unref);
            if(sd_bus_message_append(raw,"ss",watcher,"RegisteredStatusNotifierItems")>=0)
                sd_bus_call_async(bus,&list_slot,raw,list_reply,this,timeout_us);
        }
    }
    static int watcher_signal(sd_bus_message* m,void* data,sd_bus_error*) {
        auto& self=*static_cast<State*>(data);
        auto sender=sd_bus_message_get_sender(m), member=sd_bus_message_get_member(m);
        if(self.owns||!sender||self.watcher_owner!=sender||!member)return 0;
        const char* id{};
        if(sd_bus_message_read(m,"s",&id)<=0)return 0;
        if(std::strcmp(member,"StatusNotifierItemRegistered")==0)self.add(id);
        else if(std::strcmp(member,"StatusNotifierItemUnregistered")==0)self.remove(id);
        return 0;
    }
    void claim() {
        const int r=sd_bus_request_name(bus,watcher,0);
        owns=r>0;
        watcher_owner=owns?unique:owner(bus,watcher);
        if(!owns)external();
    }
    static int name_changed(sd_bus_message* m,void* data,sd_bus_error*) {
        auto& self=*static_cast<State*>(data);
        const char *name{},*old{},*now{};
        if(sd_bus_message_read(m,"sss",&name,&old,&now)<0)return 0;
        if(std::strcmp(name,watcher)==0 && !self.owns) {
            if(self.watcher_owner==now)return 0;
            self.list_slot=sd_bus_slot_unref(self.list_slot);
            self.items.clear();self.close_menu();self.publish();
            self.watcher_owner=now;
            if(*now)self.external();else self.claim();
            return 0;
        }
        if(!*old||std::strcmp(old,now)==0)return 0;
        std::vector<std::string> gone;
        for(auto& [id,it]:self.items)if(it->service==name||it->unique==name)gone.push_back(id);
        for(auto& id:gone)self.remove(id);
        if(self.hosts.erase(name))sd_bus_emit_signal(self.bus,watcher_path,watcher,"StatusNotifierHostUnregistered","");
        return 0;
    }
    bool start(sd_bus* connection,std::function<void()> callback) {
        bus=connection;changed=std::move(callback);
        const char* id{};
        if(!bus||sd_bus_get_unique_name(bus,&id)<0)return false;
        unique=id;roots=files::data_roots();
        // KDE hosts conventionally advertise an org.kde.StatusNotifierHost-* name.
        // Never queue or replace another owner, even for this process-specific name.
        auto suffix=unique.substr(1);
        std::ranges::replace(suffix,'.','-');
        host_name="org.kde.StatusNotifierHost-"+std::to_string(getpid())+"-"+suffix;
        if(sd_bus_request_name(bus,host_name.c_str(),0)<=0)host_name.clear();
        static const sd_bus_vtable vtable[]={
            SD_BUS_VTABLE_START(0),
            SD_BUS_METHOD("RegisterStatusNotifierItem","s","",register_item,SD_BUS_VTABLE_UNPRIVILEGED),
            SD_BUS_METHOD("RegisterStatusNotifierHost","s","",register_host,SD_BUS_VTABLE_UNPRIVILEGED),
            SD_BUS_PROPERTY("RegisteredStatusNotifierItems","as",get_items,0,SD_BUS_VTABLE_PROPERTY_EMITS_CHANGE),
            SD_BUS_PROPERTY("IsStatusNotifierHostRegistered","b",get_host,0,SD_BUS_VTABLE_PROPERTY_CONST),
            SD_BUS_PROPERTY("ProtocolVersion","i",get_version,0,SD_BUS_VTABLE_PROPERTY_CONST),
            SD_BUS_SIGNAL("StatusNotifierItemRegistered","s",0),
            SD_BUS_SIGNAL("StatusNotifierItemUnregistered","s",0),
            SD_BUS_SIGNAL("StatusNotifierHostRegistered","",0),
            SD_BUS_SIGNAL("StatusNotifierHostUnregistered","",0),
            SD_BUS_VTABLE_END
        };
        auto match=[&](const char* sender,const char* path,const char* iface,const char* member,sd_bus_message_handler_t handler){
            sd_bus_slot* slot{};
            if(sd_bus_match_signal(bus,&slot,sender,path,iface,member,handler,this)<0)return false;
            slots.push_back(slot);return true;
        };
        sd_bus_slot* object{};
        if(sd_bus_add_object_vtable(bus,&object,watcher_path,watcher,vtable,this)<0)return false;
        slots.push_back(object);
        if(!match("org.freedesktop.DBus","/org/freedesktop/DBus","org.freedesktop.DBus","NameOwnerChanged",name_changed)||
           !match(nullptr,watcher_path,watcher,nullptr,watcher_signal)||
           !match(nullptr,nullptr,item_iface,nullptr,item_signal)||
           !match(nullptr,nullptr,properties,"PropertiesChanged",item_signal)||
           !match(nullptr,nullptr,menu_iface,"LayoutUpdated",menu_signal)||
           !match(nullptr,nullptr,menu_iface,"ItemsPropertiesUpdated",menu_signal))return false;
        claim();
        return true;
    }
    void close_menu() {
        menu_slot=sd_bus_slot_unref(menu_slot);
        menu_owner.clear();menu_path.clear();menu_id.clear();
        if(menu_entries.empty())return;
        menu_entries.clear();if(changed)changed();
    }
    static std::string menu_label(const char* label) {
        if(!label)return {};
        std::string result;
        std::string_view value(label,std::min<std::size_t>(strlen(label),256));
        while(!value.empty()){
            auto c=g_utf8_get_char_validated(value.data(),value.size());
            if(c==static_cast<gunichar>(-2))break;
            if(c==static_cast<gunichar>(-1)){value.remove_prefix(1);continue;}
            auto n=std::size_t(g_utf8_next_char(value.data())-value.data());
            if(!g_unichar_iscntrl(c)&&c!=0x061c&&c!=0x200e&&c!=0x200f&&
               !(c>=0x202a&&c<=0x202e)&&!(c>=0x2066&&c<=0x2069)){
                if(c!='_')result.append(value.substr(0,n));
            }
            value.remove_prefix(n);
        }
        return result;
    }
    static int menu_reply(sd_bus_message* m,void* data,sd_bus_error*) {
        auto& self=*static_cast<State*>(data);
        self.menu_slot=sd_bus_slot_unref(self.menu_slot);
        if(sd_bus_message_is_method_error(m,nullptr)>0||self.menu_id.empty())return 0;
        uint32_t revision{};
        int32_t root{};
        if(sd_bus_message_read(m,"u",&revision)<=0||
           sd_bus_message_enter_container(m,'r',"ia{sv}av")<=0||
           sd_bus_message_read(m,"i",&root)<=0||root!=0||
           sd_bus_message_skip(m,"a{sv}")<0||sd_bus_message_enter_container(m,'a',"v")<=0)return 0;
        std::vector<MenuEntry> entries;
        std::set<int32_t> seen;
        for(unsigned n=0;n<64&&entries.size()<24;++n){
            if(sd_bus_message_enter_container(m,'v',"(ia{sv}av)")<=0)break;
            if(sd_bus_message_enter_container(m,'r',"ia{sv}av")<=0)return 0;
            MenuEntry entry;entry.enabled=true;
            bool visible=true, separator=false;
            if(sd_bus_message_read(m,"i",&entry.id)<=0||sd_bus_message_enter_container(m,'a',"{sv}")<=0)return 0;
            while(sd_bus_message_enter_container(m,'e',"sv")>0) {
                const char* key{};char type{};const char* sig{};
                if(sd_bus_message_read(m,"s",&key)<=0||sd_bus_message_peek_type(m,&type,&sig)<=0)return 0;
                std::string_view prop(key);
                if((prop=="label"||prop=="type"||prop=="children-display")&&std::strcmp(sig,"s")==0){
                    const char* value{};
                    if(sd_bus_message_read(m,"v","s",&value)<0)return 0;
                    if(prop=="label")entry.label=menu_label(value);
                    else if(prop=="type")separator=std::strcmp(value,"separator")==0;
                    else if(std::strcmp(value,"submenu")==0)entry.enabled=false;
                } else if((prop=="enabled"||prop=="visible")&&std::strcmp(sig,"b")==0){
                    int value{};if(sd_bus_message_read(m,"v","b",&value)<0)return 0;
                    if(prop=="enabled")entry.enabled=entry.enabled&&value;else visible=value;
                } else if(sd_bus_message_skip(m,"v")<0)return 0;
                if(sd_bus_message_exit_container(m)<0)return 0;
            }
            if(sd_bus_message_exit_container(m)<0||sd_bus_message_skip(m,"av")<0||
               sd_bus_message_exit_container(m)<0||sd_bus_message_exit_container(m)<0)return 0;
            if(!visible || entry.id==0 || !seen.insert(entry.id).second)continue;
            if(separator) {
                if(!entries.empty() && !entries.back().separator) {
                    entry.separator=true;entry.enabled=false;entry.label.clear();
                    entries.push_back(std::move(entry));
                }
            } else if(!entry.label.empty())entries.push_back(std::move(entry));
        }
        if(!entries.empty() && entries.back().separator)entries.pop_back();
        if(!entries.empty()){self.menu_entries=std::move(entries);if(self.changed)self.changed();}
        return 0;
    }
    static int menu_signal(sd_bus_message* m,void* data,sd_bus_error*) {
        auto& self=*static_cast<State*>(data);
        auto sender=sd_bus_message_get_sender(m),path=sd_bus_message_get_path(m);
        // An open menu's cached IDs must not target newly substituted actions.
        if(!self.menu_entries.empty()&&sender&&path&&self.menu_owner==sender&&self.menu_path==path)
            self.close_menu();
        return 0;
    }
    void open_menu(Item& it) {
        close_menu();
        menu_owner=it.unique;menu_path=it.menu_path;menu_id=it.id;
        sd_bus_message* raw{};
        // Give menu-only apps a chance to populate lazy entries before GetLayout.
        if(sd_bus_message_new_method_call(bus,&raw,menu_owner.c_str(),menu_path.c_str(),menu_iface,"AboutToShow")>=0){
            Message m(raw,sd_bus_message_unref);
            if(sd_bus_message_append(raw,"i",int32_t(0))>=0){
                sd_bus_message_set_expect_reply(raw,0);sd_bus_send(bus,raw,nullptr);
            }
        }
        raw=nullptr;
        if(sd_bus_message_new_method_call(bus,&raw,menu_owner.c_str(),menu_path.c_str(),menu_iface,"GetLayout")<0)return;
        Message m(raw,sd_bus_message_unref);
        if(sd_bus_message_append(raw,"iias",0,1,5,"label","enabled","visible","type","children-display")>=0)
            sd_bus_call_async(bus,&menu_slot,raw,menu_reply,this,timeout_us);
    }
    void choose(int32_t id) {
        const auto found=std::ranges::find_if(menu_entries,[&](auto& entry){return entry.id==id&&entry.enabled;});
        if(found==menu_entries.end())return;
        auto it=items.find(menu_id);
        if(it==items.end()||it->second->unique!=menu_owner||it->second->menu_path!=menu_path){close_menu();return;}
        sd_bus_message* raw{};
        if(sd_bus_message_new_method_call(bus,&raw,menu_owner.c_str(),menu_path.c_str(),menu_iface,"Event")>=0){
            Message m(raw,sd_bus_message_unref);
            if(sd_bus_message_append(raw,"isvu",id,"clicked","i",int32_t(0),uint32_t(0))>=0){
                sd_bus_message_set_expect_reply(raw,0);sd_bus_send(bus,raw,nullptr);
            }
        }
        close_menu();
    }
    void click(std::string_view id,bool context,int x,int y) {
        auto i=items.find(std::string(id));
        if(i==items.end()||!i->second->active||i->second->status=="Passive")return;
        auto& it=*i->second;
        if((context||it.menu)&&!it.menu_path.empty()){open_menu(it);return;}
        close_menu();
        sd_bus_message* raw{};
        if(sd_bus_message_new_method_call(bus,&raw,it.unique.c_str(),it.path.c_str(),item_iface,
            context||it.menu?"ContextMenu":"Activate")<0)return;
        Message m(raw,sd_bus_message_unref);
        if(sd_bus_message_append(raw,"ii",int32_t(x),int32_t(y))>=0) {
            sd_bus_message_set_expect_reply(raw,0);
            sd_bus_send(bus,raw,nullptr);
        }
    }
};
Tray::Tray()=default;
Tray::~Tray()=default;
bool Tray::start(sd_bus* bus,std::function<void()> changed) {
    stop();
    auto state=std::make_unique<State>();
    if(!state->start(bus,std::move(changed)))return false;
    state_=std::move(state);return true;
}
void Tray::stop(){state_.reset();}
const std::vector<Widget>& Tray::widgets() const {
    static const std::vector<Widget> empty;
    return state_?state_->display:empty;
}
const std::vector<Tray::MenuEntry>& Tray::menu() const {
    static const std::vector<MenuEntry> empty;
    return state_?state_->menu_entries:empty;
}
void Tray::choose(int32_t id){if(state_)state_->choose(id);}
void Tray::close_menu(){if(state_)state_->close_menu();}
void Tray::click(std::string_view id,bool context,int x,int y){if(state_)state_->click(id,context,x,y);}
}
