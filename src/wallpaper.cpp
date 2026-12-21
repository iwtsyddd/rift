#include "wallpaper.hpp"
#include <algorithm>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/mman.h>
#include <utility>
#include <unistd.h>
#include <vector>

namespace rift::eidos {
namespace {
constexpr off_t max_encoded = 16 * 1024 * 1024;
constexpr unsigned max_side = 4096, max_pixels = 4096 * 2160;
bool is_wallpaper(const struct stat& st) {
    return S_ISREG(st.st_mode) && st.st_uid == geteuid() &&
        !(st.st_mode & (S_IWGRP | S_IWOTH)) && st.st_size >= 33 && st.st_size <= max_encoded;
}
bool identical(const struct stat& a, const struct stat& b) {
    return a.st_dev == b.st_dev && a.st_ino == b.st_ino && a.st_mode == b.st_mode &&
        a.st_uid == b.st_uid && a.st_gid == b.st_gid && a.st_size == b.st_size &&
        a.st_mtim.tv_sec == b.st_mtim.tv_sec && a.st_mtim.tv_nsec == b.st_mtim.tv_nsec &&
        a.st_ctim.tv_sec == b.st_ctim.tv_sec && a.st_ctim.tv_nsec == b.st_ctim.tv_nsec;
}
}
bool wallpaper_unchanged(const std::string& path, const struct stat& identity) {
    struct stat st{};
    return !path.empty() && path.front() == '/' && !lstat(path.c_str(), &st) &&
        is_wallpaper(st) && identical(st, identity);
}
std::optional<WallpaperFile> read_wallpaper(const std::string& path, std::string& error) {
    error.clear();
    if (path.empty() || path.front() != '/') { error = "wallpaper path must be absolute"; return {}; }
    const int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
    if (fd < 0) { error = std::strerror(errno); return {}; }
    struct Close { int fd; ~Close() { close(fd); } } guard{fd};
    WallpaperFile file;
    if (fstat(fd, &file.identity) || !is_wallpaper(file.identity)) {
        error = "expected a regular PNG owned by you and not writable by others (up to 16 MiB)";
        return {};
    }
    file.png.resize(file.identity.st_size);
    std::size_t done{};
    while (done < file.png.size()) {
        const auto n = read(fd, file.png.data() + done, file.png.size() - done);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) { error = "wallpaper read failed or file changed"; return {}; }
        done += static_cast<std::size_t>(n);
    }
    struct stat end{};
    if (fstat(fd, &end) || !identical(file.identity, end)) {
        error = "wallpaper file changed during read";
        return {};
    }
    // Only the bytes cross into decoding; the input fd is closed on return,
    // including every short read, metadata rejection and exception.
    return file;
}
// Economy is a texture-size policy, not a change to the PNG, output or GPU format.
// The upload owns only the result. Resizing an output never re-runs this filter.
static Image prepare_wallpaper(Image image, WallpaperQuality quality, std::string& error) {
    const int w = cairo_image_surface_get_width(image.get()), h = cairo_image_surface_get_height(image.get());
    const int max_w = w >= h ? 1920 : 1080;
    const int max_h = w >= h ? 1080 : 1920;
    if (quality == WallpaperQuality::Original || (w <= max_w && h <= max_h)) return image;
    // Choose the limiting edge without cropping. Round the other dimension
    // to the nearest pixel; the decoder caps both inputs at 4096.
    const bool limit_width = w * max_h >= h * max_w;
    const auto fit = [](int size, int limit, int edge) {
        return std::max(1, (size * limit + edge / 2) / edge);
    };
    const int dw = limit_width ? max_w : fit(w, max_h, h);
    const int dh = limit_width ? fit(h, max_w, w) : max_h;
    // Vulkan releases the CPU upload after import; Pixman can retain a Cairo
    // reference, independent of Image. Return large pixel pages at the last
    // Cairo reference rather than leaving them in the process allocator.
    const int stride = cairo_format_stride_for_width(CAIRO_FORMAT_RGB24, dw);
    const auto bytes = static_cast<std::size_t>(stride) * dh;
    struct Mapping {
        void* data = MAP_FAILED;
        std::size_t bytes = 0;
        ~Mapping() { if (data != MAP_FAILED) munmap(data, bytes); }
    };
    auto stored = std::make_unique<Mapping>();
    stored->bytes = bytes;
    stored->data = mmap(nullptr, bytes, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (stored->data == MAP_FAILED) { error = "could not allocate economy wallpaper"; return {}; }
    Image reduced(cairo_image_surface_create_for_data(static_cast<unsigned char*>(stored->data), CAIRO_FORMAT_RGB24,
                                                       dw, dh, stride), cairo_surface_destroy);
    static cairo_user_data_key_t pixel_storage;
    // Keep ownership local if Cairo cannot attach it.
    if (cairo_surface_set_user_data(reduced.get(), &pixel_storage, stored.get(), [](void* p) {
            delete static_cast<Mapping*>(p);
        }) != CAIRO_STATUS_SUCCESS) {
        error = "could not attach economy wallpaper storage"; return {};
    }
    stored.release();
    cairo_t* cr = cairo_create(reduced.get());
    cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
    cairo_scale(cr, double(dw) / w, double(dh) / h);
    cairo_set_source_surface(cr, image.get(), 0, 0);
    cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_BEST);
    cairo_pattern_set_extend(cairo_get_source(cr), CAIRO_EXTEND_PAD);
    cairo_paint(cr);
    const auto status = cairo_status(cr);
    cairo_destroy(cr);
    cairo_surface_flush(reduced.get());
    if (status != CAIRO_STATUS_SUCCESS || cairo_surface_status(reduced.get()) != CAIRO_STATUS_SUCCESS) {
        error = "could not resize economy wallpaper";
        return {};
    }
    return reduced;
}

Image decode_wallpaper(std::span<const unsigned char> data, std::uint32_t color, std::string& error,
                       WallpaperQuality quality) {
    error.clear();
    auto image = decode_png(data, max_side, max_pixels);
    if (!image) {
        error="invalid PNG or dimensions exceed 4096 per side / 8,847,360 pixels";
        return {};
    }
    const auto format = cairo_image_surface_get_format(image.get());
    if (format == CAIRO_FORMAT_RGB24) return prepare_wallpaper(std::move(image), quality, error);
    if (format != CAIRO_FORMAT_ARGB32) { error="unsupported PNG pixel format"; return {}; }
    // Flatten premultiplied Cairo pixels in place. Pixman and Vulkan then
    // display the same transparency result with just one opaque texture and
    // no blending or output-sized scratch buffer during redraws.
    cairo_surface_flush(image.get());
    auto* pixels = cairo_image_surface_get_data(image.get());
    const int stride = cairo_image_surface_get_stride(image.get());
    const int width = cairo_image_surface_get_width(image.get()), height = cairo_image_surface_get_height(image.get());
    for (int y=0;y<height;++y) {
        auto* row = reinterpret_cast<std::uint32_t*>(pixels+y*stride);
        for (int x=0;x<width;++x) {
            const auto v = row[x];
            const unsigned transparent = 255-(v>>24);
            if (!transparent) continue;
            const auto mix = [&](unsigned shift) {
                return ((v>>shift)&255) + ((((color>>(shift+8))&255)*transparent+127)/255);
            };
            row[x] = 0xff000000u | (mix(16)<<16) | (mix(8)<<8) | mix(0);
        }
    }
    cairo_surface_mark_dirty(image.get());
    return prepare_wallpaper(std::move(image), quality, error);
}
}
