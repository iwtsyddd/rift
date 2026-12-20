#include "launcher_icons.hpp"
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <fcntl.h>
#include <span>
#include <unistd.h>

namespace rift::eidos {
namespace {
constexpr int thumb=32;
constexpr std::size_t encoded_limit=512*1024;
AppIcon png(const files::Root& root, const std::filesystem::path& subtree, const std::filesystem::path& path) {
    // Nonblocking open prevents FIFOs from hanging the compositor, even on replacement.
    const auto rel=path.lexically_relative(root.data/subtree);
    if (rel.empty() || *rel.begin()==".." || path.extension()!=".png" || access(path.c_str(),F_OK)) return {};
    auto file=files::inspect(root,subtree,path,encoded_limit);
    if (!file) return {};
    const int fd=open(file->path.c_str(),O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC);
    if (fd<0) return {};
    struct Close { int fd; ~Close(){close(fd);} } guard{fd};
    struct stat st{};
    if (fstat(fd,&st) || !files::unchanged(*file,{file->path,st})) return {};
    std::vector<unsigned char> data(st.st_size);
    std::size_t pos=0;
    while (pos<data.size()) {
        auto n=read(fd,data.data()+pos,data.size()-pos);
        if (n<=0) return {};
        pos+=n;
    }
    const unsigned char header[]={137,80,78,71,13,10,26,10,0,0,0,13,'I','H','D','R'};
    if (data.size()<33 || std::memcmp(data.data(),header,sizeof(header))) return {};
    auto u32=[&](std::size_t i){ return std::uint32_t(data[i])<<24 | std::uint32_t(data[i+1])<<16 |
        std::uint32_t(data[i+2])<<8 | data[i+3]; };
    auto w=u32(16), h=u32(20);
    if (!w || !h || w>512 || h>512) return {};
    // PNG metadata is not needed. Drop ancillary chunks (notably compressed
    // text and ICC profiles) before libpng sees them; keep transparency.
    std::vector<unsigned char> pixels(data.begin(),data.begin()+8);
    bool end=false;
    for (pos=8; pos+12<=data.size();) {
        auto len=u32(pos);
        if (len>data.size()-pos-12) return {};
        std::string_view type(reinterpret_cast<char*>(data.data()+pos+4),4);
        if (pos!=8 && type=="IHDR") return {};
        if (type=="IHDR" || type=="PLTE" || type=="IDAT" || type=="tRNS" || type=="IEND")
            pixels.insert(pixels.end(),data.begin()+pos,data.begin()+pos+12+len);
        else if (!(data[pos+4]&32)) return {};
        pos+=12+len;
        if (type=="IEND") {end=true;break;}
    }
    if (!end) return {};
    std::span<const unsigned char> input(pixels);
    AppIcon image(cairo_image_surface_create_from_png_stream([](void* context,unsigned char* out,unsigned n){
        auto& bytes=*static_cast<std::span<const unsigned char>*>(context);
        if (n>bytes.size()) return CAIRO_STATUS_READ_ERROR;
        std::memcpy(out,bytes.data(),n); bytes=bytes.subspan(n); return CAIRO_STATUS_SUCCESS;
    },&input),cairo_surface_destroy);
    if (cairo_surface_status(image.get())!=CAIRO_STATUS_SUCCESS) return {};
    AppIcon result(cairo_image_surface_create(CAIRO_FORMAT_ARGB32,thumb,thumb),cairo_surface_destroy);
    if (cairo_surface_status(result.get())!=CAIRO_STATUS_SUCCESS) return {};
    auto cr=cairo_create(result.get());
    const double scale=double(thumb)/std::max(w,h);
    cairo_translate(cr,(thumb-w*scale)/2,(thumb-h*scale)/2);
    cairo_scale(cr,scale,scale);
    cairo_set_source_surface(cr,image.get(),0,0); cairo_paint(cr); cairo_destroy(cr);
    return result;
}
}
AppIcon load_app_icon(std::string_view icon, const std::vector<files::Root>& roots) {
    if (icon.empty() || icon.size()>1024) return {};
    std::filesystem::path name(icon);
    if (name.is_absolute()) {
        for (auto& root:roots)
            for (auto dir:{"icons","pixmaps"}) if (auto img=png(root,dir,name)) return img;
        return {};
    }
    if (name.has_parent_path() || name=="." || name=="..") return {};
    if (name.extension()!=".png") name+=".png";
    for (auto& root:roots) {
        for (auto size:{"32x32","24x24","48x48","22x22","16x16","64x64","96x96","128x128","256x256","512x512"})
            if (auto img=png(root,"icons",root.data/"icons/hicolor"/size/"apps"/name)) return img;
        if (auto img=png(root,"pixmaps",root.data/"pixmaps"/name)) return img;
    }
    return {};
}
}
