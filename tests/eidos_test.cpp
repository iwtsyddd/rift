#include "eidos.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <limits>
#include <source_location>
#include <stdexcept>
#include <string>

namespace {
using namespace rift;
using namespace rift::eidos;

void check(bool value, std::source_location loc = std::source_location::current()) {
    if (!value) {
        std::cerr << loc.file_name() << ':' << loc.line() << ": check failed\n";
        std::exit(1);
    }
}

using Color = std::array<std::uint8_t, 4>;
constexpr Color bg{23, 26, 33, 255}, active{56, 91, 130, 255}, idle{32, 36, 45, 255};

Color pixel(const Panel& p, int x, int y) {
    Color c{};
    std::copy_n(p.rgba.begin() + y * p.stride + x * 4, 4, c.begin());
    return c;
}

bool inside(const Rect& r, int x, int y) {
    return x >= r.x && x < r.x + r.width && y >= r.y && y < r.y + r.height;
}

void geometry_and_channels() {
    const std::array windows{Window{89, {}, {}}, Window{3, {}, {}}};
    const auto p = render_panel(257, windows, 3);
    const std::vector<Tab> expected{{89, {6, 4, 120, 24}}, {3, {132, 4, 119, 24}}};
    check(p.tabs == expected);
    check(p.width == 257 && p.height == 32 && p.stride == 1028 && p.rgba.size() == 32896);
    for (int y = 0; y < p.height; ++y)
        for (int x = 0; x < p.width; ++x)
            check(pixel(p, x, y) == (inside(expected[0].rect, x, y) ? idle :
                                     inside(expected[1].rect, x, y) ? active : bg));
    auto swapped = render_panel(257, windows, 89);
    check(swapped.tabs == expected);
    check(pixel(swapped, 6, 4) == active && pixel(swapped, 132, 4) == idle);
}

void text_and_clipping() {
    const std::string title = "терминал / проект";
    const std::string long_title(16000, 'W');
    std::array windows{Window{89, long_title, "org.example"}, Window{3, {}, title}};
    const auto p = render_panel(257, windows, 3);
    windows[0].title = windows[0].app_id = {};
    auto without_long = render_panel(257, windows, 3);
    bool saw_text = false;
    for (int y = 0; y < p.height; ++y)
        for (int x = 0; x < p.width; ++x)
            if (pixel(p, x, y) != pixel(without_long, x, y)) {
                check(inside({14, 4, 104, 24}, x, y));
                saw_text = true;
            }
    check(saw_text && p.tabs == without_long.tabs);
    windows[1].title = title;
    windows[1].app_id = "unused";
    check(without_long.rgba == render_panel(257, windows, 3).rgba);
    windows[1].title = windows[1].app_id = {};
    check(without_long.rgba != render_panel(257, windows, 3).rgba);
    windows[1].title = std::string_view{"A\xff\0B\nC", 6};
    check(render_panel(257, windows, 3).tabs == p.tabs);
}

void extremes_and_overflow() {
    std::array windows{Window{9, "first", {}}, Window{8, "second", {}}, Window{3, "third", {}}};
    const auto empty = render_panel(0, windows);
    check(empty.width == 0 && empty.height == 0 && empty.rgba.empty() && empty.tabs.empty());
    check(render_panel(1, windows).tabs.empty());
    auto narrow = render_panel(13, windows, 3);
    check(narrow.tabs == std::vector<Tab>{{3, {6, 4, 1, 24}}});
    check(pixel(narrow, 6, 4) == active);
    check(render_panel(160, windows, 3).tabs == std::vector<Tab>{{9, {6,4,71,24}}, {3, {83,4,71,24}}});
    check(render_panel(160, windows, 77).tabs[1].id == 8);
    auto wide = render_panel(max_panel_width, {});
    check(wide.tabs.empty() && pixel(wide, wide.width - 1, 31) == bg);
    for (int bad : {-1, max_panel_width + 1, std::numeric_limits<int>::max()}) {
        bool rejected = false;
        try { (void)render_panel(bad, {}); } catch (const std::invalid_argument&) { rejected = true; }
        check(rejected);
    }
}

// Optional sample exported from the same public entry point and real pixel
// buffer as the tests; input contains only these two invented windows.
void sample(const char* path) {
    const std::array windows{Window{89, "Терминал · Rift", "foot"},
                             Window{3, "Notes · длинный заголовок документа", "notes"}};
    const auto p = render_panel(400, windows, 89);
    std::ofstream out(path, std::ios::binary);
    out << "P6\n" << p.width << ' ' << p.height << "\n255\n";
    for (std::size_t i = 0; i < p.rgba.size(); i += 4)
        out.write(reinterpret_cast<const char*>(p.rgba.data() + i), 3);
    out.close();
    check(out.good());
}
} // namespace

int main(int argc, char** argv) {
    geometry_and_channels();
    text_and_clipping();
    extremes_and_overflow();
    if (argc == 2) sample(argv[1]);
    std::cout << "Eidos: geometry/format, UTF-8/clip, bounds/overflow passed\n";
}
