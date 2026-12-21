#include "nested_session.hpp"

namespace rift::nested {

void Session::set_selection(void* data) {
    // wlroots checked the requesting seat client and serial before emitting this event.
    auto* e=static_cast<wlr_seat_request_set_selection_event*>(data);
    wlr_seat_set_selection(seat,e->source,e->serial);
}

void Session::load_bindings(bool startup) {
    rift::Bindings next;
    std::string error;
    if (!rift::load_bindings_file(next, error)) {
        std::fprintf(stderr,"rift: key bindings unchanged: %s\n",error.c_str());
        return;
    }
    bindings = next;
    // Switching the base modifier while it is held would leak an
    // unmatched press/release to the client. Apply it only on startup.
    if (startup) binding_mod = next.alt ? WLR_MODIFIER_ALT : WLR_MODIFIER_LOGO;
}

void Session::perform(Action cmd) {
    if (drag) return;
    switch (cmd) {
    case Action::next: case Action::previous: select(neighbor(active(), cmd == Action::next)); break;
    case Action::reload: load_bindings(false); reload_theme(); widget_service.reload(); break;
    case Action::toggle_floating: toggle_floating(); break;
    case Action::quick_settings: open_quick(); break;
    case Action::launcher: open_launcher(); break;
    case Action::toggle_maximize: case Action::fullscreen:
        if (active() && focus_available()) {
            if (cmd == Action::fullscreen) mode().fullscreen = !mode().fullscreen;
            else {
                mode().maximized = mode().fullscreen || !mode().maximized;
                mode().fullscreen = false;
            }
            arrange();
            pointer.refresh();
        }
        break;
    case Action::count: break;
    case Action::terminal: spawn_command(bindings.terminal_argv()); break;
    case Action::close: if (active() && active()->mapped) wlr_xdg_toplevel_send_close(active()->top); break;
    }
}

std::optional<rift::Bindings::Target> Session::binding(uint32_t code, xkb_keysym_t sym) const {
    const auto mods = wlr_keyboard_get_modifiers(kb);
    if (!(mods & binding_mod) || (mods & ~(binding_mod | WLR_MODIFIER_SHIFT | WLR_MODIFIER_CTRL |
                                            WLR_MODIFIER_CAPS | WLR_MODIFIER_MOD2))) return {};
    const unsigned extra = ((mods & WLR_MODIFIER_SHIFT) ? rift::shift : 0u) |
                           ((mods & WLR_MODIFIER_CTRL) ? rift::ctrl : 0u);
    if (extra & rift::shift) {
        // Shift+1 is configured as "Shift+1", not "Shift+exclam".
        // Resolve level 0 of the current group, not a hardcoded US layout.
        const auto group = xkb_state_key_get_layout(kb->xkb_state, code+8);
        const xkb_keysym_t* syms{};
        if (xkb_keymap_key_get_syms_by_level(kb->keymap,code+8,group,0,&syms)==1) sym=syms[0];
    }
    return bindings.lookup({sym,extra});
}

wlr_keyboard_modifiers Session::visible_mods() const {
    auto m = kb->modifiers;
    const auto index = kb->mod_indexes[std::countr_zero(binding_mod)];
    if (!pass_modifier && !wlr_seat_keyboard_has_grab(seat) && index < 32) {
        const auto mask = ~(uint32_t{1} << index);
        m.depressed &= mask;
        m.latched &= mask;
    }
    return m;
}

void Session::publish_modifier() {
    for (const auto& [code, time] : pending_mod)
        wlr_seat_keyboard_notify_key(seat, time, code, WL_KEYBOARD_KEY_STATE_PRESSED);
    pending_mod.clear();
    pass_modifier = true;
    auto m = visible_mods();
    wlr_seat_keyboard_notify_modifiers(seat, &m);
}

void Session::publish_for_mouse() {
    if (kb && !pass_modifier && (!pending_mod.empty() || (wlr_keyboard_get_modifiers(kb) & binding_mod)))
        publish_modifier();
}

void Session::focus() {
    auto* surface = !launcher.visible && !quick && active() && active()->mapped && active()->tile ? active()->top->base->surface : nullptr;
    if (!surface) wlr_seat_keyboard_notify_clear_focus(seat);
    else if (kb && seat->keyboard_state.focused_surface != surface) {
        std::array<uint32_t, WLR_KEYBOARD_KEYS_CAP> keys{};
        auto end = std::copy_if(kb->keycodes, kb->keycodes + kb->num_keycodes, keys.begin(),
            [this](auto code){ return !consumed.contains(code) && !pending_mod.contains(code); });
        auto m = visible_mods();
        wlr_seat_keyboard_notify_enter(seat, surface, keys.data(), end - keys.begin(), &m);
    }
}

void Session::on_key(void* p) {
    auto* e = static_cast<wlr_keyboard_key_event*>(p);
    const auto code = e->keycode;
    const bool released = e->state == WL_KEYBOARD_KEY_STATE_RELEASED;
    if (consumed.contains(code)) {
        if (released) consumed.erase(code);
        return; // Includes repeat and release even if the modifier was released first.
    }
    const auto sym = xkb_state_key_get_one_sym(kb->xkb_state, code + 8);
    if (launcher.visible || quick) {
        if (released) pending_mod.erase(code);
        else {
            consumed.insert(code);
            auto match = binding(code,sym);
            if (match && *match == rift::Bindings::Target(Action::reload)) perform(Action::reload);
            else if(quick) {if(match && *match==rift::Bindings::Target(Action::quick_settings))close_quick();else quick_key(sym);}
            else launcher_key(sym,code);
        }
        return;
    }
    const bool mod_key = binding_mod == WLR_MODIFIER_ALT
        ? sym == XKB_KEY_Alt_L || sym == XKB_KEY_Alt_R
        : sym == XKB_KEY_Super_L || sym == XKB_KEY_Super_R;
    const bool grabbed = wlr_seat_keyboard_has_grab(seat);
    if (pending_mod.contains(code)) {
        if (released) {
            if (modifier_used) { pending_mod.erase(code); return; }
            publish_modifier();
        } else return;
    } else if (mod_key && !grabbed && !pass_modifier && e->state == WL_KEYBOARD_KEY_STATE_PRESSED) {
        pending_mod.emplace(code, e->time_msec);
        return;
    } else if (!grabbed && e->state == WL_KEYBOARD_KEY_STATE_PRESSED) {
        if (auto cmd = binding(code,sym)) {
            consumed.insert(code); // before focus sends an enter containing held keys
            modifier_used = true;
            if (auto* action = std::get_if<Action>(&*cmd)) perform(*action);
            else if (auto* workspace = std::get_if<rift::WorkspaceCommand>(&*cmd)) workspace_key(*workspace);
            else spawn_command(*std::get<const rift::Argv*>(*cmd));
            return;
        }
    }
    // Shift/Ctrl are ordinary client keys, but they can also extend a WM
    // chord. Do not publish the pending base Mod until a non-modifier or
    // a mouse button actually needs it.
    const bool extra_mod = sym == XKB_KEY_Shift_L || sym == XKB_KEY_Shift_R ||
                           sym == XKB_KEY_Control_L || sym == XKB_KEY_Control_R;
    if (!released && !extra_mod && !pass_modifier && (!pending_mod.empty() || (wlr_keyboard_get_modifiers(kb) & binding_mod)))
        publish_modifier();
    wlr_seat_keyboard_notify_key(seat, e->time_msec, code, e->state);
}

void Session::on_modifiers(void*) {
    if (!(wlr_keyboard_get_modifiers(kb) & binding_mod) && pending_mod.empty()) {
        modifier_used = false;
        pass_modifier = false;
    }
    auto m = visible_mods();
    if (!launcher.visible && !quick) wlr_seat_keyboard_notify_modifiers(seat, &m);
}

void Session::on_keyboard_gone(void*) {
    drag.reset();
    keyboard_gone.reset(); key.reset(); mods.reset();
    kb = nullptr;
    consumed.clear(); pending_mod.clear(); modifier_used = pass_modifier = false;
    close_launcher();close_quick();
    wlr_seat_set_keyboard(seat, nullptr);
    wlr_seat_set_capabilities(seat, seat->capabilities & ~WL_SEAT_CAPABILITY_KEYBOARD);
}

void Session::on_input(void* p) {
    auto* dev = static_cast<wlr_input_device*>(p);
    if (dev->type != WLR_INPUT_DEVICE_KEYBOARD || kb) return;
    kb = wlr_keyboard_from_input_device(dev);
    // A nested seat can announce its keyboard before sending a usable map.
    // Do not expose NO_KEYMAP to clients: install the local XKB rules default
    // only if needed. wlroots forwards any later host keymap through the seat.
    if (!kb->keymap) {
        auto* context = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
        auto* keymap = context ? xkb_keymap_new_from_names(
            context, nullptr, XKB_KEYMAP_COMPILE_NO_FLAGS) : nullptr;
        const bool mapped = keymap && wlr_keyboard_set_keymap(kb, keymap);
        if (keymap) xkb_keymap_unref(keymap);
        if (context) xkb_context_unref(context);
        if (!mapped) {
            kb = nullptr;
            std::fputs("rift: unable to load a keyboard keymap\n", stderr);
            return;
        }
    }
    wlr_seat_set_keyboard(seat, kb);
    wlr_seat_set_capabilities(seat, seat->capabilities | WL_SEAT_CAPABILITY_KEYBOARD);
    key.connect<&Session::on_key>(&kb->events.key, this);
    mods.connect<&Session::on_modifiers>(&kb->events.modifiers, this);
    keyboard_gone.connect<&Session::on_keyboard_gone>(&dev->events.destroy, this);
    focus();
}

} // namespace rift::nested
