#include "theme.hpp"
#include <iostream>
using namespace rift::eidos;
int main() {
    Style current;
    std::string err;
    if (!parse_theme("local size = 9; return {height = 4*size, edge='bottom', background='#10203040', foreground='#abcdEF', border_width=8, border_active='#bbccdd09', border_inactive='#123456', open_duration_ms=1000, layout_duration_ms=95, open_mode='scale'}",current,err) ||
        current.edge != rift::PanelEdge::Bottom || current.height != 36 ||
        current.border_width != 8 || current.border_active != 0xbbccdd09 || current.border_inactive != 0x123456ff ||
        current.open_mode != OpenMode::Scale || current.layout_duration_ms != 95 || current.open_duration_ms != 1000 || current.background != 0x10203040 || current.foreground != 0xabcdefff) return 1;
    auto old = current;
    for (auto bad : {"return {", "while true do end", "local s='xxxxxxxx'; while true do s=s..s end",
         "return {edge='left'}", "return 42", "return {}, {}", "return {height=4}", "return {height=80.5}",
         "return {foreground='#abcd'}", "return {background='#12345g'}", "return {extra=1}",
         "return {border_width=-1}", "return {border_width=9}", "return {border_width=1.5}",
         "return {open_mode='zoom'}", "return {open_mode=1}", "return {layout_duration_ms=-1}",
         "return {layout_duration_ms=1001}", "return {layout_duration_ms=.5}", "return {open_duration_ms=1001}", "return {open_duration_ms='0'}", "return {open_duration_ms=-1}",
         "return {border_inactive='#zz33ff'}", "return {border_active=42}", "return {1,2}", "return {height='36'}", "\033Lua", "return os.execute('')",
         "return io.open('')", "return require('os')", "return debug.sethook()", "return load('')",
         "return dofile('')", "return package.loadlib('','')", "return coroutine.create(function() end)"}) {
        if (parse_theme(bad,current,err) || current != old || err.empty()) { std::cerr << bad; return 1; }
    }
    if (parse_theme(std::string(16385,' '),current,err) || current != old) return 1;
    if (!parse_theme("return {border_width=0,open_duration_ms=0}",current,err) || current.border_width || current.open_duration_ms) return 1;
    if (!parse_theme("return {}",current,err) || current != Style{}) return 1;
}
