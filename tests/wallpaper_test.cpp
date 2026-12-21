#include "wallpaper.hpp"
#include <cassert>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>
#include <sys/stat.h>
#include <unistd.h>

namespace fs = std::filesystem;
using namespace rift::eidos;
int main() {
    char dir[]="/tmp/rift-wallpaper-test-XXXXXX";
    assert(mkdtemp(dir));
    struct Cleanup { const char* path; ~Cleanup(){fs::remove_all(path);} } cleanup{dir};
    auto path=fs::path(dir)/"in.png";
    Image buf(cairo_image_surface_create(CAIRO_FORMAT_ARGB32,8,2),cairo_surface_destroy);
    auto* cr=cairo_create(buf.get());
    cairo_set_source_rgba(cr,1,0,0,.5); cairo_paint(cr); cairo_destroy(cr);
    assert(cairo_surface_write_to_png(buf.get(),path.c_str())==CAIRO_STATUS_SUCCESS);
    std::string err;
    auto file = read_wallpaper(path, err);
    assert(file && wallpaper_unchanged(path, file->identity));
    auto loaded = decode_wallpaper(file->png, 0x204060ff, err);
    assert(loaded && err.empty());
    assert(cairo_image_surface_get_width(loaded.get())==8 && cairo_image_surface_get_height(loaded.get())==2);
    assert(*reinterpret_cast<const uint32_t*>(cairo_image_surface_get_data(loaded.get()))==0xff902030);
    auto reject=[&](const fs::path& p) { assert(!read_wallpaper(p,err) && !err.empty()); };
    reject(dir); reject("in.png"); reject(path.parent_path()/"missing.png");
    assert(chmod(path.c_str(),0666)==0); reject(path);
    assert(!wallpaper_unchanged(path,file->identity)); assert(chmod(path.c_str(),0600)==0);
    auto link=fs::path(dir)/"link.png";
    fs::create_symlink(path,link); reject(link);
    auto pipe=fs::path(dir)/"pipe.png";
    assert(mkfifo(pipe.c_str(),0600)==0); reject(pipe);
    auto invalid=fs::path(dir)/"invalid.png";
    {
        std::ofstream out(invalid,std::ios::binary);
        out << std::string(45,'a');
    }
    auto bad = read_wallpaper(invalid, err);
    assert(bad && !decode_wallpaper(bad->png, 0, err) && !err.empty());
    assert(truncate(invalid.c_str(),16*1024*1024+1)==0); reject(invalid);
    {   // IHDR must be checked before passing the bytes to the decoder.
        std::ifstream in(path,std::ios::binary);
        std::vector<unsigned char> data((std::istreambuf_iterator<char>(in)),{});
        assert(decode_png(data,8,16));
        assert(!decode_png(data,7,16) && !decode_png(data,8,15));
        data[16]=0xff; assert(!decode_png(data,4096,4096*2160));
        data[16]=0; data.resize(37); assert(!decode_png(data,4096,4096*2160));
        // An atomic replacement is not the previous asset, even at the same path.
        auto next = path.parent_path()/"next.png";
        assert(cairo_surface_write_to_png(buf.get(), next.c_str()) == CAIRO_STATUS_SUCCESS);
        fs::rename(next, path);
        assert(!wallpaper_unchanged(path, file->identity));
    }
}
