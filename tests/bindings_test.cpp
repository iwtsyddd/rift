#include "bindings.hpp"
#include <iostream>
using namespace rift;
int main() {
    Bindings b;
    std::string err;
    auto is = [&](xkb_keysym_t sym, Action action, unsigned extra=0) {
        return b.lookup({sym,extra}) == Bindings::Target(action);
    };
    if (!is(XKB_KEY_space,Action::launcher) || !is(XKB_KEY_r,Action::reload) ||
        !is(XKB_KEY_t,Action::terminal) || !is(XKB_KEY_Return,Action::terminal) ||
        b.alt || !b.focus_follows_mouse || b.starts_floating("Socksicle.desktop")) return 1;
    if (!parse_bindings("# sample\n modifier = alt\nlauncher = Mod+F8\r\nnext=Mod+k\nprevious=Mod+j",b,err) ||
        !b.alt || !is(XKB_KEY_F8,Action::launcher) || !is(XKB_KEY_k,Action::next) || b.lookup({XKB_KEY_space})) return 1;
    if (!is(XKB_KEY_s,Action::quick_settings) || !parse_bindings("next=Mod+s",b,err) || !is(XKB_KEY_s,Action::next)) return 1;
    if (!is(XKB_KEY_v,Action::toggle_floating) || !parse_bindings("next=Mod+v",b,err) || !is(XKB_KEY_v,Action::next)) return 1;
    // The new alias must give way to an older config; original Return stays.
    if (!parse_bindings("next=Mod+t",b,err) || !is(XKB_KEY_t,Action::next) || !is(XKB_KEY_Return,Action::terminal)) return 1;
    if (!parse_bindings("modifier=alt\ntoggle_maximize= Mod+F9, Mod+F10\nclose=none\n"
        "focus_follows_mouse=false\nterminal_command=foot --title 'term x'\n"
        "float = Socksicle.desktop\nfloat = org.example.Player\n"
        "exec Mod+Shift+Ctrl+b = echo '$HOME' > 'space here' \"\"\n",b,err) ||
        !is(XKB_KEY_F9,Action::toggle_maximize) || !is(XKB_KEY_F10,Action::toggle_maximize) ||
        b.lookup({XKB_KEY_m}) || b.lookup({XKB_KEY_q}) || b.focus_follows_mouse ||
        b.terminal_command!=Argv{"foot","--title","term x"} || b.custom.size()!=1 ||
        b.custom[0].argv!=Argv{"echo","$HOME",">","space here",""} ||
        b.lookup({XKB_KEY_B,ctrl|shift}) != Bindings::Target(&b.custom[0].argv) || b.lookup({XKB_KEY_b,shift})) return 1;
    if (!b.starts_floating("Socksicle.desktop") || !b.starts_floating("org.example.Player") ||
        b.starts_floating("socksicle.desktop") || b.starts_floating("Socksicle") ||
        b.starts_floating("Socksicle.desktop.beta")) return 1;
    Bindings capture;
    if (capture.lookup({XKB_KEY_Print,no_mod})!=Bindings::Target(Action::screenshot) ||
        capture.lookup({XKB_KEY_Print}) || capture.lookup({XKB_KEY_a,no_mod}) ||
        !parse_bindings("screenshot=Mod+F8",capture,err) || capture.lookup({XKB_KEY_Print,no_mod}) ||
        capture.lookup({XKB_KEY_F8})!=Bindings::Target(Action::screenshot) ||
        !parse_bindings("screenshot=none",capture,err) || capture.lookup({XKB_KEY_Print,no_mod}) ||
        parse_bindings("screenshot=a",capture,err) || !parse_bindings("screenshot=Print",capture,err)) return 1;
    constexpr Chord region = {XKB_KEY_s,no_mod|ctrl|shift};
    if (capture.lookup(region)!=Bindings::Target(Action::screenshot_region) ||
        capture.lookup({XKB_KEY_s,no_mod|ctrl}) || capture.lookup({XKB_KEY_s,no_mod|shift}) ||
        chord_name(region)!="Ctrl+Shift+s" ||
        !parse_bindings("screenshot_region=Mod+F9",capture,err) || capture.lookup(region) ||
        capture.lookup({XKB_KEY_F9})!=Bindings::Target(Action::screenshot_region) ||
        !parse_bindings("screenshot_region=Ctrl+Shift+F9",capture,err) ||
        capture.lookup({XKB_KEY_F9,no_mod|shift|ctrl})!=Bindings::Target(Action::screenshot_region) ||
        !parse_bindings("screenshot_region=none",capture,err) || capture.lookup(region) ||
        parse_bindings("screenshot_region=s",capture,err)) return 1;
    const auto old = b.keys;
    const auto old_floats = b.float_app_ids;
    for (auto bad : {"launcher=Mod+j","launcher=Ctrl+Space","launcher=Mod+Shift_L","launcher=Mod+garbage",
                    "close=Mod+q,Mod+Q","close=Mod+q,","close=,Mod+q","close=none,Mod+Q",
                    "next=Mod+j, Mod+F10\ntoggle_maximize=Mod+F10","close=Mod+F1,Mod+F2,Mod+F3,Mod+F4,Mod+F5,Mod+F6,Mod+F7,Mod+F8,Mod+F9",
                    "shell=Mod+m","launcher=Mod+F8;whoami","launcher=Mod+F8\nlauncher=Mod+F9",
                    "modifier=super\nmodifier=alt","modifier=shift","launcher=","reload=Mod+r+Shift",
                    "launcher=Mod+Ctrl+Ctrl+x","exec Mod+r = ls", "exec Ctrl+b=echo", "exec Mod+x=\"\"",
                    "exec Mod+x=cmd 'unclosed","terminal_command= ","terminal_command=a\nterminal_command=b",
                    "focus_follows_mouse=1","exec Mod+Shift+Ctrl+b=a\nexec Mod+Ctrl+Shift+b=b",
                    "exec Mod+t=a\nterminal=Mod+t", "float=", "float=Socksicle.desktop\nfloat=Socksicle.desktop",
                    "float=Socksicle*", "float=Socksicle desktop"})
        if (parse_bindings(bad,b,err) || b.keys!=old || !b.alt || b.focus_follows_mouse ||
            b.custom.size()!=1 || b.float_app_ids!=old_floats || err.empty()) { std::cerr << bad; return 1; }
    if (parse_bindings(std::string("terminal_command=a\0b",20),b,err)) return 1;
    if (!parse_bindings("fullscreen=Mod+Shift+F11",b,err) || !is(XKB_KEY_F11,Action::fullscreen,shift) ||
        b.lookup({XKB_KEY_F11}) || b.lookup({XKB_KEY_f})) return 1;
    if (!parse_bindings("",b,err) || !is(XKB_KEY_f,Action::fullscreen) || !b.focus_follows_mouse || b.alt ||
        !b.custom.empty() || !b.float_app_ids.empty() || !is(XKB_KEY_space,Action::launcher)) return 1;
    for (std::size_t i=0; i<workspace_count; ++i) {
        const auto key=static_cast<xkb_keysym_t>(XKB_KEY_1+i);
        if (b.lookup({key}) != Bindings::Target(WorkspaceCommand{i,false}) ||
            b.lookup({key,shift}) != Bindings::Target(WorkspaceCommand{i,true})) return 1;
    }
    if (!parse_bindings("exec Mod+Shift+1=legacy-tool\nnext=Mod+2\nworkspace_3=Mod+4\nsend_to_workspace_5=none",b,err) ||
        b.lookup({XKB_KEY_1,shift}) != Bindings::Target(&b.custom[0].argv) || !is(XKB_KEY_2,Action::next) ||
        b.lookup({XKB_KEY_3}) || b.lookup({XKB_KEY_4}) != Bindings::Target(WorkspaceCommand{2,false}) ||
        b.lookup({XKB_KEY_5,shift})) return 1;
    const auto old_workspaces=b.keys;
    if (parse_bindings("workspace_1=Mod+Shift+9\nsend_to_workspace_9=Mod+Shift+9",b,err) ||
        b.keys != old_workspaces || b.custom.size()!=1) return 1;
}
