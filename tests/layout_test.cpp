#include "layout.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <optional>
#include <source_location>
#include <span>
#include <utility>
#include <vector>

namespace {

using rift::calculate_layout;
using rift::PanelEdge;
using rift::PanelReserve;
using rift::Placement;
using rift::Rect;
using rift::Size;
using rift::WindowId;
using rift::WindowSpec;

void check(bool condition, std::source_location where = std::source_location::current()) {
    if (!condition) {
        std::cerr << where.file_name() << ':' << where.line() << ": check failed in "
                  << where.function_name() << '\n';
        std::exit(EXIT_FAILURE);
    }
}

void exact_three_window_fixture() {
    const std::array windows{WindowSpec{50}, WindowSpec{3}, WindowSpec{12}};
    const std::vector<Placement> expected{
        {50, Rect{0, 32, 960, 524}},
        {3, Rect{960, 32, 960, 1048}},
        {12, Rect{0, 556, 960, 524}},
    };
    check(calculate_layout({1920, 1080}, {PanelEdge::Top, 32}, windows, 3) == expected);
}

void zero_one_two_and_panel_visibility() {
    const std::array windows{WindowSpec{9}, WindowSpec{1}};
    const std::span<const WindowSpec> one{windows.data(), 1};
    check(calculate_layout({15, 11}, {}, {}).empty());
    for (const auto edge : {PanelEdge::None, PanelEdge::Top, PanelEdge::Bottom}) {
        const auto y = edge == PanelEdge::Top ? 3 : 0;
        const auto height = edge == PanelEdge::None ? 11 : 8;
        const std::vector<Placement> single{{9, Rect{0, y, 15, height}}};
        const std::vector<Placement> pair{
            {9, Rect{0, y, 7, height}},
            {1, Rect{7, y, 8, height}},
        };
        check(calculate_layout({15, 11}, {edge, 3}, one) == single);
        check(calculate_layout({15, 11}, {edge, 3}, windows, 1) == pair);
    }
}

void entire_remainders_and_opening_order() {
    const std::array windows{
        WindowSpec{3},
        WindowSpec{1},
        WindowSpec{4},
        WindowSpec{2},
    };
    const std::vector<Placement> expected{
        {3, Rect{0, 1, 4, 4}},
        {1, Rect{4, 1, 5, 4}},
        {4, Rect{0, 5, 4, 4}},
        {2, Rect{4, 5, 5, 4}},
    };
    check(calculate_layout({9, 9}, {PanelEdge::Top, 1}, windows, 1) == expected);
    check(calculate_layout({9, 9}, {PanelEdge::Top, 1}, windows, 3) == expected);
    check(calculate_layout({9, 9}, {PanelEdge::Top, 1}, windows) == expected);

    const auto after_close =
        calculate_layout({9, 9}, {PanelEdge::Top, 1}, std::span{windows}.subspan(1));
    check(after_close == std::vector<Placement>{
                             {1, Rect{0, 1, 4, 4}},
                             {4, Rect{4, 1, 5, 8}},
                             {2, Rect{0, 5, 4, 4}},
                         });
}

void minimums_keep_ids_and_resize_restores_tiles() {
    const std::array windows{WindowSpec{10, 0, 3}, WindowSpec{5, 5, 0}, WindowSpec{1, 0, 3}};
    struct FallbackCase {
        Size size;
        PanelReserve panel;
        Rect area;
    };
    for (const auto &test : {
             FallbackCase{{4, 8}, {PanelEdge::Top, 1}, {0, 1, 4, 7}},    // minimum width is 5
             FallbackCase{{9, 3}, {PanelEdge::Bottom, 1}, {0, 0, 9, 2}}, // minimum height is 3
         }) {
        using FocusCase = std::pair<std::optional<WindowId>, WindowId>;
        for (const auto &[active, visible] : {
                 FocusCase{1, 1},
                 FocusCase{5, 5},
                 FocusCase{std::nullopt, 10},
                 FocusCase{99, 10},
             }) {
            const auto result = calculate_layout(test.size, test.panel, windows, active);
            check(result.size() == windows.size());
            for (std::size_t i = 0; i < windows.size(); ++i) {
                check(result[i] ==
                      Placement{
                          windows[i].id,
                          windows[i].id == visible ? std::optional{test.area} : std::nullopt,
                      });
            }
        }
    }
    // These once selected a single full-size client even though all three fit.
    check(calculate_layout({8,8}, {PanelEdge::Top,1}, windows) == std::vector<Placement>{
        {10, Rect{0,1,3,3}}, {5, Rect{3,1,5,7}}, {1, Rect{0,4,3,4}}});
    check(calculate_layout({9,6}, {PanelEdge::Bottom,1}, windows) == std::vector<Placement>{
        {10, Rect{0,0,2,5}}, {5, Rect{4,0,5,5}}, {1, Rect{2,0,2,5}}});
    check(calculate_layout({9, 7}, {PanelEdge::Top, 1}, windows, 5) == std::vector<Placement>{
                                                                           {10, Rect{0, 1, 4, 3}},
                                                                           {5, Rect{4, 1, 5, 6}},
                                                                           {1, Rect{0, 4, 4, 3}},
                                                                       });
}

void minimums_shift_or_rotate_a_split_before_hiding_peers() {
    // Measured when opening panels in an actual Dolphin next to Kitty.
    const std::array pair{WindowSpec{1}, WindowSpec{2,430,480}};
    for (const auto focus : {1,2}) {
        check(calculate_layout({800,600}, {PanelEdge::Top,28}, pair, focus) ==
              std::vector<Placement>{{1, Rect{0,28,370,572}}, {2, Rect{370,28,430,572}}});
        const std::array wide{WindowSpec{1,310,100}, WindowSpec{2,500,140}};
        check(calculate_layout({800,600}, {}, wide, focus) ==
              std::vector<Placement>{{1, Rect{0,0,800,300}}, {2, Rect{0,300,800,300}}});
        const std::array tall{WindowSpec{1,1,550}, WindowSpec{2,1,400}};
        check(calculate_layout({400,900}, {}, tall, focus) ==
              std::vector<Placement>{{1, Rect{0,0,200,900}}, {2, Rect{200,0,200,900}}});
    }
    const std::array triple{WindowSpec{1,460,100}, WindowSpec{2}, WindowSpec{3,350,100}};
    check(calculate_layout({1000,600}, {}, triple) ==
          std::vector<Placement>{{1, Rect{0,0,500,300}}, {2, Rect{500,0,500,600}},
                                 {3, Rect{0,300,500,300}}});
}
void zero_area_negative_sizes_and_oversized_panels() {
    constexpr auto min = std::numeric_limits<std::int32_t>::min();
    constexpr auto max = std::numeric_limits<std::int32_t>::max();
    const std::array windows{WindowSpec{7}, WindowSpec{8}};
    const std::vector<Placement> expected{{7, std::nullopt}, {8, std::nullopt}};
    using EmptyCase = std::pair<Size, PanelReserve>;
    for (const auto &[size, panel] : {
             EmptyCase{{0, 42}, {}},
             EmptyCase{{10, 0}, {}},
             EmptyCase{{min, 8}, {}},
             EmptyCase{{8, min}, {PanelEdge::Top, 12}},
             EmptyCase{{9, 8}, {PanelEdge::Top, max}},
             EmptyCase{{9, 8}, {PanelEdge::Bottom, 8}},
         }) {
        check(calculate_layout(size, panel, windows, 8) == expected);
    }
    check(calculate_layout({8, 4}, {PanelEdge::Top, min}, windows) ==
          calculate_layout({8, 4}, {}, windows));
}

void more_rows_than_pixels_and_oversized_minimums() {
    constexpr auto max = std::numeric_limits<std::int32_t>::max();
    const std::array windows{
        WindowSpec{2},
        WindowSpec{3},
        WindowSpec{4, max, max},
        WindowSpec{1},
    };
    for (const Size size : {Size{1, 1}, Size{1, 10}, Size{100, 2}, Size{100, 9}}) {
        check(calculate_layout(size, {}, windows, 4) ==
              std::vector<Placement>{
                  {2, std::nullopt},
                  {3, std::nullopt},
                  {4, Rect{0, 0, size.width, size.height}},
                  {1, std::nullopt},
              });
    }
    const std::array oversized{WindowSpec{8, max, max}};
    check(calculate_layout({4, 2}, {}, oversized) == std::vector<Placement>{{8, Rect{0, 0, 4, 2}}});
}

void appearance_respects_cells_and_minimums() {
    const std::array three{WindowSpec{1}, WindowSpec{2}, WindowSpec{3}};
    check(rift::tile_layout({1918,1029}, {}, std::span{three}.first(2)) ==
          std::vector<Placement>{{1, Rect{4,4,950,1021}}, {2, Rect{964,4,950,1021}}});
    check(rift::tile_layout({1918,1029}, {}, std::span{three}.first(1)) ==
          std::vector<Placement>{{1, Rect{4,4,1910,1021}}});
    check(rift::tile_layout({100,90}, {PanelEdge::Top,10}, three) ==
          std::vector<Placement>{{1, Rect{4,14,41,31}}, {2, Rect{55,14,41,72}},
                                 {3, Rect{4,55,41,31}}});
    const std::array tight{WindowSpec{1,20,19}, WindowSpec{2,20,20}};
    check(rift::tile_layout({40,20}, {}, tight) ==
          std::vector<Placement>{{1, Rect{0,0,20,19}}, {2, Rect{20,0,20,20}}});
    check(rift::tile_layout({30,20}, {}, tight, 2) ==
          std::vector<Placement>{{1, {}}, {2, Rect{4,0,22,20}}});
    check(rift::tile_layout({1,1}, {}, tight, 2) ==
          std::vector<Placement>{{1, {}}, {2, Rect{0,0,1,1}}});
}

void maximum_coordinates_do_not_overflow() {
    constexpr auto max = std::numeric_limits<std::int32_t>::max();
    const std::array windows{WindowSpec{8}, WindowSpec{9}, WindowSpec{7}};
    check(calculate_layout({max, max}, {PanelEdge::Top, max - 3}, windows) ==
          std::vector<Placement>{
              {8, Rect{0, max - 3, max / 4, 3}},
              {9, Rect{max / 2, max - 3, max / 2 + 1, 3}},
              {7, Rect{max / 4, max - 3, max / 2 - max / 4, 3}},
          });
}

void growing_bisects_one_cell_and_does_not_depend_on_focus() {
    std::array<WindowSpec, 24> windows{};
    for (std::size_t i = 0; i < windows.size(); ++i) windows[i].id = 117 - i;
    for (Size size : {Size{1860,1000}, Size{1000,1860}, Size{800,800}}) {
        auto prev = calculate_layout(size, {}, std::span{windows}.first(1));
        for (std::size_t n = 2; n <= windows.size(); ++n) {
            auto visible = std::span{windows}.first(n);
            auto now = calculate_layout(size, {}, visible, windows[n-1].id);
            check(now == calculate_layout(size, {}, visible, windows[0].id));
            unsigned splits = 0;
            for (std::size_t i = 0; i < n-1; ++i) {
                check(now[i].id == prev[i].id && now[i].rect && prev[i].rect && now.back().rect);
                if (now[i] == prev[i]) continue;
                ++splits;
                auto a = *now[i].rect, b = *now.back().rect, old = *prev[i].rect;
                check(a.x == old.x && a.y == old.y);
                if (old.width >= old.height)
                    check(a.height == old.height && b == Rect{a.x+a.width, a.y, old.width-a.width, a.height});
                else
                    check(a.width == old.width && b == Rect{a.x, a.y+a.height, a.width, old.height-a.height});
            }
            check(splits == 1);
            // Closing the newest must exactly restore all prior cells.
            check(prev == calculate_layout(size, {}, visible.first(n-1)));
            prev = std::move(now);
        }
    }
}

void drag_clamps_split_to_descendants_and_keeps_default_partition() {
    const std::array windows{WindowSpec{1,130,100},WindowSpec{2,160,50},WindowSpec{3,42,110},WindowSpec{4,70,90}};
    const Size size{800,600};
    std::vector<rift::Split> seams;
    auto base=calculate_layout(size,{},windows);
    check(base==calculate_layout(size,{},windows,std::nullopt,{},&seams) && seams.size()==3);
    const rift::SplitRatios ratios{{2,{true,.99}}, {3,{false,.99}}, {4,{false,0.}}};
    auto moved=calculate_layout(size,{},windows,std::nullopt,ratios,&seams);
    check(seams[0].across && seams[0].cut==640 && !seams[1].across && seams[1].cut==490);
    check(!seams[2].across && seams[2].cut==50);
    for(size_t n=0;n<windows.size();++n) {
        check(moved[n].rect && moved[n].rect->width>=windows[n].min_width &&
              moved[n].rect->height>=windows[n].min_height);
    }
    const auto single=calculate_layout(size,{},std::span{windows}.first(1),std::nullopt,ratios,&seams);
    check(seams.empty() && single.size()==1);
}

void every_available_pixel_has_exactly_one_owner() {
    const std::array windows{
        WindowSpec{0}, WindowSpec{1}, WindowSpec{2}, WindowSpec{3}, WindowSpec{4}, WindowSpec{5},
    };
    for (int width = 0; width < 10; ++width) {
        for (int height = 0; height < 10; ++height) {
            for (const auto edge : {PanelEdge::None, PanelEdge::Top, PanelEdge::Bottom}) {
                const int start = edge == PanelEdge::Top ? 3 : 0;
                const int end = edge == PanelEdge::Bottom ? height - 3 : height;
                for (std::size_t count = 1; count <= windows.size(); ++count) {
                    const auto placements = calculate_layout({width, height}, {edge, 3},
                                                             std::span{windows}.first(count), 1);
                    for (const auto &p : placements) {
                        if (p.rect) {
                            const Rect &r = *p.rect;
                            check(r.x >= 0 && r.y >= start && r.width > 0 && r.height > 0);
                            check(r.x + r.width <= width && r.y + r.height <= end);
                        }
                    }
                    for (int y = 0; y < height; ++y) {
                        for (int x = 0; x < width; ++x) {
                            int hits = 0;
                            for (const auto &p : placements) {
                                if (p.rect) {
                                    const Rect &r = *p.rect;
                                    hits += x >= r.x && x < r.x + r.width && y >= r.y &&
                                            y < r.y + r.height;
                                }
                            }
                            check(hits == ((y >= start && y < end) ? 1 : 0));
                        }
                    }
                }
            }
        }
    }
}

} // namespace

int main() {
    const std::array cases{
        exact_three_window_fixture,
        zero_one_two_and_panel_visibility,
        entire_remainders_and_opening_order,
        minimums_keep_ids_and_resize_restores_tiles,
        minimums_shift_or_rotate_a_split_before_hiding_peers,
        zero_area_negative_sizes_and_oversized_panels,
        more_rows_than_pixels_and_oversized_minimums,
        appearance_respects_cells_and_minimums,
        maximum_coordinates_do_not_overflow,
        growing_bisects_one_cell_and_does_not_depend_on_focus,
        drag_clamps_split_to_descendants_and_keeps_default_partition,
        every_available_pixel_has_exactly_one_owner,
    };
    for (const auto test : cases) {
        test();
    }
    std::cout << cases.size() << " layout tests passed\n";
}
