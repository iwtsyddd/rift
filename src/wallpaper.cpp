#include "wallpaper.hpp"
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <sys/stat.h>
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
Image decode_wallpaper(std::span<const unsigned char> data, std::uint32_t color, std::string& error) {
    error.clear();
    auto image = decode_png(data, max_side, max_pixels);
    if (!image) {
        error="invalid PNG or dimensions exceed 4096 per side / 8,847,360 pixels";
        return {};
    }
    const auto format = cairo_image_surface_get_format(image.get());
    if (format == CAIRO_FORMAT_RGB24) return image;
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
    return image;
}
}
