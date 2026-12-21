#include "png_image.hpp"
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string_view>

namespace rift::eidos {
namespace {
using Bytes = std::span<const unsigned char>;
std::uint32_t u32(Bytes b) {
    return std::uint32_t(b[0]) << 24 | std::uint32_t(b[1]) << 16 | std::uint32_t(b[2]) << 8 | b[3];
}
std::string_view type(Bytes b) {
    return {reinterpret_cast<const char*>(b.data() + 4), 4};
}
bool pass_chunk(std::string_view t) {
    return t == "IHDR" || t == "PLTE" || t == "IDAT" || t == "tRNS" || t == "IEND";
}
struct PngStream {
    Bytes chunks;
    Bytes current;
    static cairo_status_t read(void* context, unsigned char* out, unsigned count) {
        auto& self = *static_cast<PngStream*>(context);
        while (count) {
            if (self.current.empty()) {
                if (self.chunks.empty()) return CAIRO_STATUS_READ_ERROR;
                const auto length = 12 + std::size_t(u32(self.chunks));
                if (pass_chunk(type(self.chunks))) self.current = self.chunks.first(length);
                self.chunks = self.chunks.subspan(length);
                continue;
            }
            const auto part = std::min<std::size_t>(count, self.current.size());
            std::memcpy(out, self.current.data(), part);
            self.current = self.current.subspan(part);
            count -= part;
            out += part;
        }
        return CAIRO_STATUS_SUCCESS;
    }
};
}
Image decode_png(std::span<const unsigned char> data, unsigned max_side, unsigned max_pixels) {
    const unsigned char header[]{137,80,78,71,13,10,26,10,0,0,0,13,'I','H','D','R'};
    if (data.size() < 33 || std::memcmp(data.data(), header, sizeof(header))) return {};
    const auto w = u32(data.subspan(16)), h = u32(data.subspan(20));
    if (!w || !h || w > max_side || h > max_side || w > max_pixels / h) return {};
    // Validate the chunk edges once, then stream the filtered slices directly
    // to Cairo. Drop ancillary text/ICC etc. while keeping transparency.
    for (std::size_t pos = 8; pos + 12 <= data.size();) {
        const auto rest = data.subspan(pos);
        const auto len = u32(rest);
        if (len > rest.size() - 12) return {};
        const auto t = type(rest);
        if ((pos != 8 && t == "IHDR") || (!pass_chunk(t) && !(rest[4] & 32))) return {};
        pos += 12 + std::size_t(len);
        if (t != "IEND") continue;
        PngStream input{data.subspan(8, pos - 8), data.first(8)};
        Image image(cairo_image_surface_create_from_png_stream(PngStream::read, &input), cairo_surface_destroy);
        if (cairo_surface_status(image.get()) != CAIRO_STATUS_SUCCESS) return {};
        // Rift imports pixels, never embeds the original PNG in another format.
        cairo_surface_set_mime_data(image.get(), CAIRO_MIME_TYPE_PNG, nullptr, 0, nullptr, nullptr);
        return image;
    }
    return {};
}
}
