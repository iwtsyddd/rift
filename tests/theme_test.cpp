#include "theme.hpp"
#include <iostream>
using namespace rift::eidos;
int main() {
    Style current;
    std::string err;
    if (!parse_theme("local size = 9; return {height = 4*size, edge='bottom', background='#10203040', foreground='#abcdEF'}",current,err) ||
        current.edge != rift::PanelEdge::Bottom || current.height != 36 ||
        current.background != 0x10203040 || current.foreground != 0xabcdefff) return 1;
    auto old = current;
    for (auto bad : {"return {", "while true do end", "local s='xxxxxxxx'; while true do s=s..s end",
         "return {edge='left'}", "return 42", "return {}, {}", "return {height=4}", "return {height=80.5}",
         "return {foreground='#abcd'}", "return {background='#12345g'}", "return {extra=1}",
         "return {1,2}", "return {height='36'}", "\033Lua", "return os.execute('')",
         "return io.open('')", "return require('os')", "return debug.sethook()", "return load('')",
         "return dofile('')", "return package.loadlib('','')", "return coroutine.create(function() end)"}) {
        if (parse_theme(bad,current,err) || current != old || err.empty()) { std::cerr << bad; return 1; }
    }
    if (parse_theme(std::string(16385,' '),current,err) || current != old) return 1;
    if (!parse_theme("return {}",current,err) || current != Style{}) return 1;
}
