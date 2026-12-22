#include "nested_session.hpp"
#include "lifecycle.hpp"
#include "screenshot.h"
#include <wayland-client.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <linux/input-event-codes.h>
extern "C" {
#include <wlr/interfaces/wlr_keyboard.h>
#include <wlr/types/wlr_pointer.h>
}

namespace rift::nested {

void Session::on_native_device(void* data) {
    auto* device = static_cast<wlr_input_device*>(data);
    if (device->type == WLR_INPUT_DEVICE_KEYBOARD) {
        if (!native_keys.add(wlr_keyboard_from_input_device(device)))
            fail("cannot configure a native keyboard");
    } else if (device->type == WLR_INPUT_DEVICE_POINTER) {
        pointer.add_native(wlr_pointer_from_input_device(device));
    }
}

void Session::on_input_gone(void*) {
    device_added.reset(); input_gone.reset(); graphics.input = nullptr;
    fail("libinput backend stopped");
}

void Session::use_native_keyboard(wlr_keyboard* next) {
    lose_host_keyboard_focus(); key.reset(); mods.reset();
    kb = next;
    wlr_seat_set_keyboard(seat, next);
    if (next) {
        key.connect<&Session::on_key>(&next->events.key, this);
        mods.connect<&Session::on_modifiers>(&next->events.modifiers, this);
        wlr_seat_set_capabilities(seat, seat->capabilities | WL_SEAT_CAPABILITY_KEYBOARD);
        on_native_activation(nullptr);
    } else {
        wlr_seat_set_capabilities(seat, seat->capabilities & ~WL_SEAT_CAPABILITY_KEYBOARD);
    }
}

void Session::sync_native_focus() {
    if (!kb || !host_focused) return;
    // Group hotplug changes the depressed-key snapshot without a key event.
    // Re-enter with that snapshot; never run a shortcut for an inherited key.
    auto held = std::span(kb->keycodes, kb->num_keycodes);
    const auto not_held = [&](uint32_t code) { return std::find(held.begin(),held.end(),code) == held.end(); };
    if (auto code = key_repeat.key(); code && not_held(*code)) cancel_key_repeat();
    std::erase_if(consumed, not_held);
    std::erase_if(pending_mod, [&](const auto& pair){ return not_held(pair.first); });
    wlr_seat_keyboard_clear_focus(seat);
    focus();
}

void Session::resume_native_output() {
    await_seat=false;
    present_retry=false;
    pointer.native_active(true);
    if (kb) {
        host_focused=true;
        host_group=kb->modifiers.group;
        refresh_host_layout();
        focus();
    }
    rift_damage_all(&graphics);
}

void Session::on_native_activation(void*) {
    const bool active_seat = rift_native_active(&graphics);
    rift::lifecycle(active_seat ? "seat active=1" : "seat active=0");
    if (present_timer) wl_event_source_timer_update(present_timer,0);
    if (!active_seat) {
        await_seat=true;
        present_retry=false;
        pointer.native_active(false);
        lose_host_keyboard_focus();
        return;
    }
    if (graphics.output) resume_native_output();
    else try_native_rebind();
}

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
    if (cmd == Action::screenshot) { rift_shot_request(&graphics, display, seat); return; }
    if (drag) return;
    if (cmd == Action::screenshot_region) {
        if (pointer.can_select_region()) {
            cancel_key_repeat();
            rift_shot_begin_region(&graphics,display,seat,style.border_active);
            pointer.refresh();
        }
        return;
    }
    switch (cmd) {
    case Action::next: case Action::previous:
        if (auto* target = neighbor(active(), cmd == Action::next)) {
            trace_window(*target, "wm-cycle");
            select(target);
        }
        break;
    case Action::reload: load_bindings(false); reload_theme(); widget_service.reload(); break;
    case Action::toggle_floating: toggle_floating(); break;
    case Action::quick_settings: open_quick(); break;
    case Action::launcher: open_launcher(); break;
    case Action::toggle_maximize: case Action::fullscreen:
        if (active())
            trace_window(*active(), cmd == Action::fullscreen ? "wm-fullscreen" : "wm-maximize");
        if (active() && focus_available()) {
            mode().startup_maximize = false;
            if (cmd == Action::fullscreen) mode().fullscreen = !mode().fullscreen;
            else {
                mode().maximized = mode().fullscreen || !mode().maximized;
                mode().fullscreen = false;
            }
            arrange();
            pointer.refresh();
        }
        break;
    case Action::screenshot_region: case Action::screenshot: case Action::count: break;
    case Action::terminal: spawn_command(bindings.terminal_argv()); break;
    case Action::close:
        if (active() && active()->mapped) {
            trace_window(*active(), "wm-close");
            wlr_xdg_toplevel_send_close(active()->top);
        }
        break;
    }
}

std::optional<rift::Bindings::Target> Session::binding(uint32_t code, xkb_keysym_t sym) const {
    const auto mods = wlr_keyboard_get_modifiers(kb);
    if (!(mods & ~(WLR_MODIFIER_CAPS | WLR_MODIFIER_MOD2)))
        return bindings.lookup({sym, rift::no_mod});
    if (mods & ~(binding_mod | WLR_MODIFIER_SHIFT | WLR_MODIFIER_CTRL |
                 WLR_MODIFIER_CAPS | WLR_MODIFIER_MOD2)) return {};
    const unsigned extra = ((mods & binding_mod) ? 0u : rift::no_mod) | ((mods & WLR_MODIFIER_SHIFT) ? rift::shift : 0u) |
                           ((mods & WLR_MODIFIER_CTRL) ? rift::ctrl : 0u);
    const auto group = xkb_state_key_get_layout(kb->xkb_state, code + 8);
    auto base_sym = [&](xkb_layout_index_t layout, xkb_keysym_t fallback) {
        const xkb_keysym_t* syms{};
        return xkb_keymap_key_get_syms_by_level(kb->keymap, code + 8, layout, 0, &syms) == 1
            ? syms[0] : fallback;
    };
    // Shift+1 is configured as "Shift+1", not "Shift+exclam".
    if (extra & rift::shift) sym = base_sym(group, sym);
    if (auto match = bindings.lookup({sym, extra})) return match;
    // Keep Latin WM shortcuts available in Cyrillic etc. Prefer the actual
    // group (including explicit non-Latin binds); never change the client's key.
    if (group == XKB_LAYOUT_INVALID || sym <= XKB_KEY_asciitilde) return {};
    for (xkb_layout_index_t i = 0; i < xkb_keymap_num_layouts_for_key(kb->keymap, code + 8); ++i) {
        if (i == group) continue;
        const auto latin = base_sym(i, XKB_KEY_NoSymbol);
        if ((latin >= XKB_KEY_a && latin <= XKB_KEY_z) || (latin >= XKB_KEY_A && latin <= XKB_KEY_Z))
            if (auto match = bindings.lookup({latin, extra})) return match;
    }
    return {};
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
    if (kb && host_focused && !host_entering && !pass_modifier && (!pending_mod.empty() || (wlr_keyboard_get_modifiers(kb) & binding_mod)))
        publish_modifier();
}

void Session::apply_key_repeat(wlr_keyboard* device) {
    if (!device) return;
    if (device->repeat_info.rate == style.keyboard.rate &&
        device->repeat_info.delay == style.keyboard.delay_ms) return;
    cancel_key_repeat();
    wlr_keyboard_set_repeat_info(device, style.keyboard.rate, style.keyboard.delay_ms);
}

void Session::cancel_key_repeat() {
    key_repeat.stop();
    key_repeat_owner = nullptr;
    if (key_repeat_timer) wl_event_source_timer_update(key_repeat_timer, 0);
}

bool Session::modal_repeats(xkb_keysym_t sym, uint32_t code) const {
    if (!kb || !kb->keymap || code > UINT32_MAX-8 ||
        !xkb_keymap_key_repeats(kb->keymap,code+8)) return false;
    if (quick) {
        // Space and Return activate a control; never toggle/launch on a timer.
        return sym == XKB_KEY_Tab || sym == XKB_KEY_ISO_Left_Tab ||
               sym == XKB_KEY_Up || sym == XKB_KEY_Down || sym == XKB_KEY_Left || sym == XKB_KEY_Right;
    }
    if (!launcher.visible) return false;
    switch (sym) {
    case XKB_KEY_Up: case XKB_KEY_Down: case XKB_KEY_Page_Up: case XKB_KEY_Page_Down:
    case XKB_KEY_BackSpace: return true;
    default:
        if (wlr_keyboard_get_modifiers(kb) & (WLR_MODIFIER_CTRL | WLR_MODIFIER_ALT | WLR_MODIFIER_LOGO))
            return false;
        const auto u = xkb_keysym_to_utf32(sym);
        return u >= 0x20 && !(u >= 0x7f && u < 0xa0);
    }
}

void Session::arm_key_repeat(uint32_t code) {
    key_repeat.start(code, style.keyboard, KeyRepeat::Clock::now());
    if (!key_repeat.key()) { cancel_key_repeat(); return; }
    if (!key_repeat_timer)
        key_repeat_timer = wl_event_loop_add_timer(wl_display_get_event_loop(display), repeat_key, this);
    key_repeat_owner = kb;
    if (!key_repeat_timer || wl_event_source_timer_update(key_repeat_timer,
            key_repeat.timeout_ms(KeyRepeat::Clock::now())) < 0) cancel_key_repeat();
}

int Session::repeat_key(void* data) {
    auto& s = *static_cast<Session*>(data);
    const auto code = s.key_repeat.key();
    if (!code || !s.kb || !rift_native_active(&s.graphics) || s.kb != s.key_repeat_owner || !s.host_focused || s.host_entering ||
        (!s.launcher.visible && !s.quick) || !s.consumed.contains(*code) ||
        std::find(s.kb->keycodes,s.kb->keycodes+s.kb->num_keycodes,*code) == s.kb->keycodes+s.kb->num_keycodes) {
        s.cancel_key_repeat(); return 0;
    }
    const auto sym = xkb_state_key_get_one_sym(s.kb->xkb_state,*code+8);
    if (!s.modal_repeats(sym,*code)) { s.cancel_key_repeat(); return 0; }
    if (s.key_repeat.tick(KeyRepeat::Clock::now())) {
        if (s.quick) s.quick_key(sym);
        else s.launcher_key(sym,*code);
    }
    // Painting can close the overlay. Never resurrect its timer.
    if (s.key_repeat.key() && wl_event_source_timer_update(s.key_repeat_timer,
            s.key_repeat.timeout_ms(KeyRepeat::Clock::now())) < 0) s.cancel_key_repeat();
    return 0;
}

void Session::focus() {
    auto* surface = graphics.output && kb && host_focused && !host_entering && !launcher.visible && !quick && active() && active()->mapped && active()->tile ? active()->top->base->surface : nullptr;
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
    if (!host_focused || host_entering || !rift_native_active(&graphics)) return;
    auto* e = static_cast<wlr_keyboard_key_event*>(p);
    const auto code = e->keycode;
    const bool released = e->state == WL_KEYBOARD_KEY_STATE_RELEASED;
    if (released && key_repeat.released(code)) cancel_key_repeat();
    if (consumed.contains(code)) {
        if (released) consumed.erase(code);
        return; // Includes repeat and release even if the modifier was released first.
    }
    if (graphics.native && !released) {
        const auto mods = wlr_keyboard_get_modifiers(kb);
        if ((mods & (WLR_MODIFIER_CTRL | WLR_MODIFIER_ALT)) == (WLR_MODIFIER_CTRL | WLR_MODIFIER_ALT)) {
            const unsigned vt = code >= KEY_F1 && code <= KEY_F10 ? 1 + code - KEY_F1 :
                code == KEY_F11 ? 11 : code == KEY_F12 ? 12 : 0;
            if (vt || code == KEY_ESC) {
                consumed.insert(code);
                if (vt) {
                    if (rift::trace_lifecycle()) std::fprintf(stderr,"rift-lifecycle request-vt target=%u\n",vt);
                    if (!rift_native_switch_vt(&graphics, vt)) std::fputs("rift: VT switch failed\n", stderr);
                } else {
                    rift::lifecycle("exit reason=native-emergency-shortcut");
                    wl_display_terminate(display);
                }
                return;
            }
        }
    }
    if (rift_shot_selecting(&graphics) && !released) {
        consumed.insert(code);
        if (code == KEY_ESC) { rift_shot_cancel_pending(&graphics); pointer.refresh(); }
        return;
    }
    if(!released && code==KEY_ESC) {
        const bool menu_escape=!tray.menu().empty();
        tray.close_menu();
        if(menu_escape){consumed.insert(code);return;}
    }
    if (!released && code==KEY_ESC && graphics.drag_source) {
        consumed.insert(code);
        cancel_drag();
        return;
    }
    const auto sym = xkb_state_key_get_one_sym(kb->xkb_state, code + 8);
    if (launcher.visible || quick) {
        if (released) pending_mod.erase(code);
        else {
            consumed.insert(code);
            auto match = binding(code,sym);
            if (match && *match == rift::Bindings::Target(Action::screenshot)) perform(Action::screenshot);
            else if (match && *match == rift::Bindings::Target(Action::screenshot_region)) perform(Action::screenshot_region);
            else if (match && *match == rift::Bindings::Target(Action::reload)) {
                cancel_key_repeat();
                perform(Action::reload);
            } else if (quick && match && *match == rift::Bindings::Target(Action::quick_settings)) {
                close_quick();
            } else {
                const bool repeat = modal_repeats(sym,code);
                if (quick) quick_key(sym);
                else launcher_key(sym,code);
                if (repeat && (quick || launcher.visible)) arm_key_repeat(code);
            }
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
            if (wlr_keyboard_get_modifiers(kb) & binding_mod) modifier_used = true;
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
    if (!host_focused || host_entering || !rift_native_active(&graphics)) return;
    if (graphics.native && host_group != kb->modifiers.group) {
        host_group = kb->modifiers.group;
        refresh_host_layout();
    }
    if (!(wlr_keyboard_get_modifiers(kb) & binding_mod) && pending_mod.empty()) {
        modifier_used = false;
        pass_modifier = false;
    }
    auto m = visible_mods();
    if (!launcher.visible && !quick) wlr_seat_keyboard_notify_modifiers(seat, &m);
}

void Session::refresh_host_layout() {
    std::string next;
    if (host_group && xkb_keymap_num_layouts(kb->keymap) > 1) {
        const auto* name = xkb_keymap_layout_get_name(kb->keymap, *host_group);
        const std::string_view layout = name ? name : "";
        // Use the advertised XKB name, not the group order, a key's
        // alphabet, or Rift's interface language. Unknown names get a slot
        // number rather than an invented language abbreviation.
        if (layout == "English" || layout.starts_with("English (")) next = "en";
        else if (layout == "Russian" || layout.starts_with("Russian (")) next = "ru";
        else next = "#" + std::to_string(*host_group + 1);
    }
    if (next == keyboard_layout) return;
    keyboard_layout = std::move(next);
    if (graphics.output) update_panel(style);
}

void Session::lose_host_keyboard_focus() {
    cancel_key_repeat();
    rift_shot_cancel_pending(&graphics);
    if (!host_focused) return;
    host_focused = host_entering = false;
    host_group.reset();
    refresh_host_layout();
    inherited_keys.clear();
    consumed.clear();
    pending_mod.clear();
    modifier_used = pass_modifier = false;
    cancel_drag();
    // A native wl_keyboard.leave invalidates the client's depressed keys.
    // Do not simulate taps or releases into an unfocused client or a popup.
    wlr_seat_keyboard_end_grab(seat);
    wlr_seat_keyboard_clear_focus(seat);
    if (host_device && kb) {
        while (kb->num_keycodes) {
            wlr_keyboard_key_event e{.time_msec = 0, .keycode = kb->keycodes[kb->num_keycodes - 1],
                .update_state = false, .state = WL_KEYBOARD_KEY_STATE_RELEASED};
            wlr_keyboard_notify_key(kb, &e);
        }
        wlr_keyboard_notify_modifiers(kb, 0, 0, kb->modifiers.locked, kb->modifiers.group);
    }
    tray.close_menu();
    close_launcher();
    close_quick();
}

void Session::set_host_keyboard(wl_seat* parent) {
    if (!parent) {
        lose_host_keyboard_focus();
        host_keymap_valid = false;
        if (host_keyboard) {
            if (wl_keyboard_get_version(host_keyboard) >= WL_KEYBOARD_RELEASE_SINCE_VERSION)
                wl_keyboard_release(host_keyboard);
            else wl_keyboard_destroy(host_keyboard);
            host_keyboard = nullptr;
        }
        key.reset();
        mods.reset();
        if (kb) {
            wlr_seat_set_keyboard(seat, nullptr);
            wlr_seat_set_capabilities(seat, seat->capabilities & ~WL_SEAT_CAPABILITY_KEYBOARD);
            kb = nullptr;
        }
        if (host_device) {
            wlr_keyboard_finish(host_device.get());
            host_device.reset();
        }
        return;
    }

    // The wlroots nested device simulates enter/leave as key presses/releases
    // and may not use the parent's XKB map. Keep the Wayland event boundaries
    // and the map that actually defines the parent's modifier/group indices.
    static constexpr wlr_keyboard_impl impl{.name = "rift-parent-keyboard", .led_update = nullptr};
    host_device = std::make_unique<wlr_keyboard>();
    wlr_keyboard_init(host_device.get(), &impl, "Rift parent keyboard");
    apply_key_repeat(host_device.get());
    host_keyboard = wl_seat_get_keyboard(parent);
    static constexpr wl_keyboard_listener events{
        .keymap = [](void* data, wl_keyboard*, uint32_t format, int32_t fd, uint32_t size) {
            auto& s = *static_cast<Session*>(data);
            s.cancel_key_repeat();
            const auto invalid = [&] {
                // Preserve the adapter's last usable map for existing clients,
                // but never advertise a layout from a rejected host map.
                s.host_keymap_valid = false;
                s.host_group.reset();
                s.refresh_host_layout();
            };
            struct stat st{};
            constexpr uint32_t map_limit = 16 * 1024 * 1024;
            if (format != WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1 || size < 2 || size > map_limit ||
                fstat(fd, &st) < 0 || !S_ISREG(st.st_mode) || st.st_size < size) {
                close(fd);
                invalid();
                return;
            }
            const auto* map = static_cast<const char*>(mmap(nullptr, size, PROT_READ, MAP_PRIVATE, fd, 0));
            close(fd);
            if (map == MAP_FAILED) { invalid(); return; }
            auto* context = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
            auto* keymap = context && map[size - 1] == '\0' ? xkb_keymap_new_from_buffer(
                context, map, size - 1, XKB_KEYMAP_FORMAT_TEXT_V1, XKB_KEYMAP_COMPILE_NO_FLAGS) : nullptr;
            munmap(const_cast<char*>(map), size);
            const bool installed = keymap && wlr_keyboard_set_keymap(s.host_device.get(), keymap);
            if (keymap) xkb_keymap_unref(keymap);
            if (context) xkb_context_unref(context);
            if (!installed) {
                std::fputs("rift: unable to load the parent keyboard keymap\n", stderr);
                invalid();
                return;
            }
            if (!s.kb) {
                s.kb = s.host_device.get();
                s.key.connect<&Session::on_key>(&s.kb->events.key, &s);
                s.mods.connect<&Session::on_modifiers>(&s.kb->events.modifiers, &s);
                wlr_seat_set_keyboard(s.seat, s.kb);
                wlr_seat_set_capabilities(s.seat, s.seat->capabilities | WL_SEAT_CAPABILITY_KEYBOARD);
                s.focus();
            }
            s.host_keymap_valid = true;
            // A keymap event does not replace the protocol's active group.
            // Re-evaluate the known index under the new map, unless it no
            // longer exists. Never substitute XKB's normalized group zero.
            if (s.host_group && *s.host_group >= xkb_keymap_num_layouts(s.kb->keymap))
                s.host_group.reset();
            s.refresh_host_layout();
        },
        .enter = [](void* data, wl_keyboard*, uint32_t, wl_surface* surface, wl_array* held) {
            auto& s = *static_cast<Session*>(data);
            if (surface != rift_parent_surface(&s.graphics)) return;
            s.host_focused = s.host_entering = true;
            s.inherited_keys.clear();
            // The key list is a snapshot, not commands or presses. Keys begun
            // outside Rift must not trigger a bind or send an unmatched release.
            const auto* keys = static_cast<const uint32_t*>(held->data);
            for (size_t i = 0; i < held->size / sizeof(*keys); ++i)
                s.inherited_keys.insert(keys[i]);
        },
        .leave = [](void* data, wl_keyboard*, uint32_t, wl_surface*) {
            static_cast<Session*>(data)->lose_host_keyboard_focus();
        },
        .key = [](void* data, wl_keyboard*, uint32_t, uint32_t time, uint32_t code, uint32_t state) {
            auto& s = *static_cast<Session*>(data);
            if (!s.kb || !s.host_focused || s.host_entering || code > UINT32_MAX - 8 ||
                (state != WL_KEYBOARD_KEY_STATE_PRESSED && state != WL_KEYBOARD_KEY_STATE_RELEASED)) return;
            const bool released = state == WL_KEYBOARD_KEY_STATE_RELEASED;
            if (s.inherited_keys.contains(code)) {
                if (released) s.inherited_keys.erase(code);
                return;
            }
            const auto codes = std::span(s.kb->keycodes, s.kb->num_keycodes);
            if ((std::find(codes.begin(), codes.end(), code) != codes.end()) != released) return;
            // Do not send a down we cannot balance. A different client's
            // focus may be selected before the corresponding release.
            if (!released && codes.size() == WLR_KEYBOARD_KEYS_CAP) return;
            wlr_keyboard_key_event e{.time_msec = time, .keycode = code, .update_state = false,
                                      .state = static_cast<wl_keyboard_key_state>(state)};
            wlr_keyboard_notify_key(s.kb, &e);
        },
        .modifiers = [](void* data, wl_keyboard*, uint32_t, uint32_t depressed, uint32_t latched,
                       uint32_t locked, uint32_t group) {
            auto& s = *static_cast<Session*>(data);
            if (!s.host_focused || !s.kb) return;
            wlr_keyboard_notify_modifiers(s.kb, depressed, latched, locked, group);
            // The protocol sends modifiers after enter. Do not send a new
            // child's enter using the previous host focus's modifier state.
            if (s.host_entering) {
                s.host_entering = false;
                s.focus();
            }
            const auto next = s.host_keymap_valid && group < xkb_keymap_num_layouts(s.kb->keymap)
                ? std::optional<xkb_layout_index_t>{group} : std::nullopt;
            if (next != s.host_group) {
                s.host_group = next;
                s.refresh_host_layout();
            }
        },
        // The parent (bound below v10) supplies physical transitions. Each
        // nested seat has its own repeat policy just like a native seat.
        .repeat_info = [](void*, wl_keyboard*, int32_t, int32_t) {},
    };
    wl_keyboard_add_listener(host_keyboard, &events, this);
}

} // namespace rift::nested
