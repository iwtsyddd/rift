#include "png_image.hpp"
#include <cstdint>
#include <cstring>
#include <string_view>
#include <vector>

namespace rift::eidos {
Image decode_png(std::span<const unsigned char> data, unsigned max_side, unsigned max_pixels) {
    const unsigned char header[]={137,80,78,71,13,10,26,10,0,0,0,13,'I','H','D','R'};
    if (data.size()<33 || std::memcmp(data.data(),header,sizeof(header))) return {};
    auto u32=[&](std::size_t i){ return std::uint32_t(data[i])<<24 | std::uint32_t(data[i+1])<<16 |
        std::uint32_t(data[i+2])<<8 | data[i+3]; };
    auto w=u32(16), h=u32(20);
    if (!w || !h || w>max_side || h>max_side || w>max_pixels/h) return {};
    // PNG metadata is not needed. Drop ancillary chunks (notably compressed
    // text and ICC profiles) before libpng sees them; keep transparency.
    std::vector<unsigned char> pixels(data.begin(),data.begin()+8);
    bool end=false;
    for (std::size_t pos=8; pos+12<=data.size();) {
        auto len=u32(pos);
        if (len>data.size()-pos-12) return {};
        std::string_view type(reinterpret_cast<const char*>(data.data()+pos+4),4);
        if (pos!=8 && type=="IHDR") return {};
        if (type=="IHDR" || type=="PLTE" || type=="IDAT" || type=="tRNS" || type=="IEND")
            pixels.insert(pixels.end(),data.begin()+pos,data.begin()+pos+12+len);
        else if (!(data[pos+4]&32)) return {};
        pos+=12+len;
        if (type=="IEND") {end=true;break;}
    }
    if (!end) return {};
    std::span<const unsigned char> input(pixels);
    Image image(cairo_image_surface_create_from_png_stream([](void* context,unsigned char* out,unsigned n){
        auto& bytes=*static_cast<std::span<const unsigned char>*>(context);
        if (n>bytes.size()) return CAIRO_STATUS_READ_ERROR;
        std::memcpy(out,bytes.data(),n); bytes=bytes.subspan(n); return CAIRO_STATUS_SUCCESS;
    },&input),cairo_surface_destroy);
    if (cairo_surface_status(image.get())!=CAIRO_STATUS_SUCCESS) return {};
    return image;
}
}
