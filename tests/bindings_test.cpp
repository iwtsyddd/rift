#include "bindings.hpp"
#include <iostream>
using namespace rift;
int main() {
    Bindings b;
    std::string err;
    if (b.find(XKB_KEY_space) != Action::launcher || b.find(XKB_KEY_r) != Action::reload || b.find(XKB_KEY_m) != Action::toggle_maximize || b.alt) return 1;
    if (!parse_bindings("# sample\n modifier = alt\nlauncher = Mod+F8\r\nnext=Mod+k\nprevious=Mod+j",b,err) ||
        !b.alt || b.find(XKB_KEY_F8)!=Action::launcher || b.find(XKB_KEY_k)!=Action::next || b.find(XKB_KEY_space)) return 1;
    if (!parse_bindings("modifier=alt\ntoggle_maximize= Mod+F9, Mod+F10\nclose=none",b,err) ||
        b.find(XKB_KEY_F9) != Action::toggle_maximize || b.find(XKB_KEY_F10) != Action::toggle_maximize ||
        b.find(XKB_KEY_m) || b.find(XKB_KEY_q)) return 1;
    const auto old = b.keys;
    for (auto bad : {"launcher=Mod+j","launcher=Ctrl+Space","launcher=Mod+Shift_L","launcher=Mod+garbage",
                    "close=Mod+q,Mod+Q","close=Mod+q,","close=,Mod+q","close=none,Mod+Q",
                    "next=Mod+j, Mod+F10\ntoggle_maximize=Mod+F10","close=Mod+F1,Mod+F2,Mod+F3,Mod+F4,Mod+F5,Mod+F6,Mod+F7,Mod+F8,Mod+F9",
                    "shell=Mod+m","launcher=Mod+F8;whoami","launcher=Mod+F8\nlauncher=Mod+F9",
                    "modifier=super\nmodifier=alt","modifier=shift","launcher=","reload=Mod+r+Shift"})
        if (parse_bindings(bad,b,err) || b.keys!=old || !b.alt || err.empty()) { std::cerr << bad; return 1; }
    if (!parse_bindings("fullscreen=Mod+F11",b,err) || b.find(XKB_KEY_F11)!=Action::fullscreen || b.find(XKB_KEY_f)) return 1;
    if (!parse_bindings("",b,err) || b.find(XKB_KEY_f)!=Action::fullscreen || b.alt || b.find(XKB_KEY_space)!=Action::launcher) return 1;
}
