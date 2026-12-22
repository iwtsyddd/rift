#include "notice_icons.hpp"
#include <systemd/sd-bus.h>
#include <glib.h>
#include <algorithm>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <unistd.h>

namespace rift::eidos {
namespace {
constexpr int size=64, source_limit=512;
constexpr auto bytes_limit=std::size_t(source_limit)*source_limit*4;
bool safe_name(std::string_view n) {
    return !n.empty() && n.size()<=128 && n!="." && n!=".." &&
        std::ranges::all_of(n,[](unsigned char c){
            return (c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='.'||c=='_'||c=='-';
        });
}
AppIcon resize(AppIcon source, int w,int h) {
    auto output=AppIcon(cairo_image_surface_create(CAIRO_FORMAT_ARGB32,size,size),cairo_surface_destroy);
    if(cairo_surface_status(output.get())!=CAIRO_STATUS_SUCCESS)return {};
    std::unique_ptr<cairo_t,decltype(&cairo_destroy)> cr(cairo_create(output.get()),cairo_destroy);
    auto scale=double(size)/std::max(w,h);
    cairo_translate(cr.get(),(size-w*scale)/2,(size-h*scale)/2);
    cairo_scale(cr.get(),scale,scale);
    cairo_set_source_surface(cr.get(),source.get(),0,0);
    cairo_pattern_set_extend(cairo_get_source(cr.get()),CAIRO_EXTEND_PAD);
    cairo_rectangle(cr.get(),0,0,w,h);
    cairo_fill(cr.get());
    return cairo_status(cr.get())==CAIRO_STATUS_SUCCESS?output:AppIcon{};
}
std::string desktop_icon(std::string_view id,const std::vector<files::Root>& roots) {
    if(!safe_name(id))return {};
    std::string filename(id);
    if(!filename.ends_with(".desktop"))filename+=".desktop";
    for(const auto& root:roots){
        auto path=root.data/"applications"/filename;
        auto file=files::inspect(root,"applications",path,64*1024);
        if(!file)continue;
        int fd=open(file->path.c_str(),O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC);
        if(fd<0)continue;
        struct Close{int fd;~Close(){close(fd);}} guard{fd};
        struct stat st{};
        if(fstat(fd,&st)||!files::unchanged(*file,{file->path,st}))continue;
        std::string data(st.st_size,'\0');
        std::size_t pos=0;
        while(pos<data.size()){
            auto n=read(fd,data.data()+pos,data.size()-pos);
            if(n<=0)break;
            pos+=n;
        }
        if(pos!=data.size()||fstat(fd,&st)||!files::unchanged(*file,{file->path,st}))continue;
        std::unique_ptr<GKeyFile,decltype(&g_key_file_unref)> key(g_key_file_new(),g_key_file_unref);
        if(!g_key_file_load_from_data(key.get(),data.data(),data.size(),G_KEY_FILE_NONE,nullptr))continue;
        std::unique_ptr<gchar,decltype(&g_free)> icon(g_key_file_get_string(key.get(),"Desktop Entry","Icon",nullptr),g_free);
        // Even trusted desktop metadata is resolved only inside trusted icon roots.
        if(icon&&safe_name(icon.get()))return icon.get();
        return {};
    }
    return {};
}
}
int notice_image_data(sd_bus_message* m,AppIcon& target) {
    int r=sd_bus_message_enter_container(m,'r',"iiibiiay");
    if(r<=0)return r<0?r:-EINVAL;
    int32_t w{},h{},stride{},bits{},channels{};
    int alpha{};
    if((r=sd_bus_message_read(m,"iiibii",&w,&h,&stride,&alpha,&bits,&channels))<=0)return r<0?r:-EINVAL;
    const void* bytes{};std::size_t length{};
    if((r=sd_bus_message_read_array(m,'y',&bytes,&length))<0)return r;
    if((r=sd_bus_message_exit_container(m))<0)return r;
    // Ignore malformed/overlarge hints without rejecting the notification.
    if(target||!bytes||w<=0||h<=0||w>source_limit||h>source_limit||bits!=8||
       (channels!=3&&channels!=4)||bool(alpha)!=(channels==4)||stride<w*channels||
       stride>source_limit*4||length>bytes_limit)return 0;
    const std::size_t last=std::size_t(h-1)*stride+std::size_t(w)*channels;
    if(length!=last&&length!=std::size_t(h)*stride)return 0;
    auto source=AppIcon(cairo_image_surface_create(CAIRO_FORMAT_ARGB32,w,h),cairo_surface_destroy);
    if(cairo_surface_status(source.get())!=CAIRO_STATUS_SUCCESS)return 0;
    auto* out=cairo_image_surface_get_data(source.get());
    const auto out_stride=cairo_image_surface_get_stride(source.get());
    auto* rgb=static_cast<const unsigned char*>(bytes);
    for(int y=0;y<h;++y)for(int x=0;x<w;++x){
        auto p=rgb+std::size_t(y)*stride+x*channels;
        const uint32_t a=alpha?p[3]:255;
        const auto channel=[&](int i){return (uint32_t(p[i])*a+127)/255;};
        const uint32_t pixel=(a<<24)|(channel(0)<<16)|(channel(1)<<8)|channel(2);
        std::memcpy(out+y*out_stride+x*4,&pixel,4);
    }
    cairo_surface_mark_dirty(source.get());
    target=resize(std::move(source),w,h);
    return 0;
}
AppIcon NoticeIcons::resolve(std::string_view icon,std::string_view desktop,std::string_view app) {
    // Normalize only safe basenames. Never open an absolute client path or URI.
    if(!safe_name(icon))icon={};
    if(!safe_name(desktop))desktop={};
    if(!safe_name(app))app={};
    if(icon.empty()&&desktop.empty()&&app.empty())return {};
    std::string key=std::string(icon)+"\n"+std::string(desktop)+"\n"+std::string(app);
    auto now=std::chrono::steady_clock::now();
    if(auto it=std::ranges::find(cache_,key,&Entry::key);it!=cache_.end()){
        if(it->expiry>now)return it->icon;
        cache_.erase(it);
    }
    // Cache misses can be forced by an untrusted client. Bound disk work per second.
    if(now-window_>=std::chrono::seconds(1)){window_=now;lookups_=0;}
    if(lookups_>=12)return {};
    ++lookups_;
    if(roots_.empty())roots_=files::data_roots();
    if(roots_.size()>16)roots_.resize(16);
    AppIcon result;
    if(!icon.empty())result=load_app_icon(icon,roots_);
    if(!result&&!desktop.empty()){
        if(auto name=desktop_icon(desktop,roots_);!name.empty()&&name!=icon)result=load_app_icon(name,roots_);
        if(!result){
            if(desktop.ends_with(".desktop"))desktop.remove_suffix(8);
            if(desktop!=icon)result=load_app_icon(desktop,roots_);
        }
    }
    if(!result&&!app.empty()&&app!=icon&&app!=desktop){
        std::string lower(app);
        std::ranges::transform(lower,lower.begin(),[](char c){return c>='A'&&c<='Z'?char(c-'A'+'a'):c;});
        result=load_app_icon(lower,roots_);
    }
    if(cache_.size()>=32)cache_.pop_front();
    cache_.push_back({std::move(key),result,now+(result?std::chrono::seconds(60):std::chrono::seconds(10))});
    return result;
}
}
