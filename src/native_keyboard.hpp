#pragma once
#include "hook.hpp"
#include "key_repeat.hpp"
#include <functional>
#include <list>
struct wlr_keyboard;
struct wlr_keyboard_group;
struct xkb_keymap;

namespace rift {
// A single logical keyboard: keys held on two devices are released only after
// both let go. No device file or raw host event is opened by this adapter.
class NativeKeyboard {
    struct Member {
        NativeKeyboard& owner;
        wlr_keyboard* kb;
        Hook gone;
        Member(NativeKeyboard& owner, wlr_keyboard* kb) : owner(owner), kb(kb) {}
        void remove(void*);
    };
    wlr_keyboard_group* group{};
    xkb_keymap* map{};
    KeyRepeatSettings repeat;
    std::list<Member> members;
    Hook enter, leave;
    std::function<void(wlr_keyboard*)> changed;
    std::function<void()> sync;
    void resync(void*);
    void remove(Member*);
public:
    bool init(const char* layout, const char* options, std::function<void(wlr_keyboard*)>, std::function<void()>);
    bool set_repeat(KeyRepeatSettings);
    bool add(wlr_keyboard*);
    void stop();
    ~NativeKeyboard();
};
}
