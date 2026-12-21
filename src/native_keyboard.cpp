#include "native_keyboard.hpp"
#include <algorithm>
extern "C" {
#include <wlr/types/wlr_keyboard_group.h>
}
namespace rift {
bool NativeKeyboard::init(const char* layout, const char* options, std::function<void(wlr_keyboard*)> use, std::function<void()> refresh) {
    changed = std::move(use);
    sync = std::move(refresh);
    auto* context = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
    if (!context) return false;
    // Standard XKB_DEFAULT_{RULES,MODEL,LAYOUT,VARIANT,OPTIONS}; no parent map.
    xkb_rule_names rules{};
    if (*layout) rules.layout = layout;
    if (*options) rules.options = options;
    map = xkb_keymap_new_from_names(context, &rules, XKB_KEYMAP_COMPILE_NO_FLAGS);
    xkb_context_unref(context);
    group = wlr_keyboard_group_create();
    if (!group || !map || !wlr_keyboard_set_keymap(&group->keyboard, map)) return false;
    wlr_keyboard_set_repeat_info(&group->keyboard, repeat.rate, repeat.delay_ms);
    enter.connect<&NativeKeyboard::resync>(&group->events.enter, this);
    leave.connect<&NativeKeyboard::resync>(&group->events.leave, this);
    return true;
}
bool NativeKeyboard::set_repeat(KeyRepeatSettings next) {
    if (repeat == next) return false;
    repeat = next;
    // Keep the published group and every physical member synchronized,
    // including the next keyboard joined after a settings reload.
    if (group) wlr_keyboard_set_repeat_info(&group->keyboard, repeat.rate, repeat.delay_ms);
    for (auto& m : members)
        if (m.kb->repeat_info.rate != repeat.rate || m.kb->repeat_info.delay != repeat.delay_ms)
            wlr_keyboard_set_repeat_info(m.kb, repeat.rate, repeat.delay_ms);
    return true;
}
void NativeKeyboard::resync(void*) { if (sync) sync(); }
void NativeKeyboard::Member::remove(void*) { owner.remove(this); }
bool NativeKeyboard::add(wlr_keyboard* kb) {
    if (!map || !group || !wlr_keyboard_set_keymap(kb, map)) return false;
    wlr_keyboard_set_repeat_info(kb, repeat.rate, repeat.delay_ms);
    auto& member = members.emplace_back(*this, kb);
    member.gone.connect<&Member::remove>(&kb->base.events.destroy, &member);
    if (!wlr_keyboard_group_add_keyboard(group, kb)) {
        members.pop_back();
        return false;
    }
    if (members.size() == 1) changed(&group->keyboard);
    return true;
}
void NativeKeyboard::remove(Member* member) {
    auto member_it = std::find_if(members.begin(),members.end(),[&](const Member& m){ return &m == member; });
    if (member_it == members.end()) return;
    member->gone.reset();
    if (members.size() == 1 && changed) changed(nullptr);
    wlr_keyboard_group_remove_keyboard(group, member->kb);
    members.erase(member_it);
}
void NativeKeyboard::stop() {
    enter.reset(); leave.reset();
    while (!members.empty()) remove(&members.front());
    if (group) wlr_keyboard_group_destroy(group);
    if (map) xkb_keymap_unref(map);
    group = nullptr; map = nullptr;
    changed = {}; sync = {};
}
NativeKeyboard::~NativeKeyboard() { stop(); }
}
