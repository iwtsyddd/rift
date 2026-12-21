#include "eidos.hpp"
#include <algorithm>
#include <cassert>
#include <fstream>
#include <stdexcept>
#include <string>
using namespace rift::eidos;
int main(int argc, char** argv) {
    Style style;
    auto p = render(220, style.height, style, 0);
    if (p.argb == render(220,28,style,0,{},2).argb) return 1;
    if (p.argb.back() != 0xff171a21 || p.argb == render(220,28,style,1).argb ||
        render(220,28,style,1).argb == render(220,28,style,2).argb) return 1;
    auto translucent = style;
    translucent.background = 0xff000080;
    if (render(1,1,translucent,0).argb[0] != 0x80800000) return 1;
    for (auto width : {0, max_width+1}) {
        try { render(width, 20, style, 1); return 1; } catch (const std::invalid_argument&) {}
    }
    if (argc == 1) return 0;
    if (argc != 7) return 2;
    style.background = std::stoul(argv[5], nullptr, 16);
    style.foreground = std::stoul(argv[6], nullptr, 16);
    p = render(std::stoi(argv[2]), std::stoi(argv[3]), style, std::stoul(argv[4]));
    std::ofstream out(argv[1], std::ios::binary);
    out << "P6\n" << p.width << ' ' << p.height << "\n255\n";
    for (auto v : p.argb) {
        const unsigned char rgb[]{static_cast<unsigned char>(v>>16),static_cast<unsigned char>(v>>8),
                                  static_cast<unsigned char>(v)};
        out.write(reinterpret_cast<const char*>(rgb), 3);
    }
    out.close();
    return !out;
}
