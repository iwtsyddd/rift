#include "nested_session.hpp"
#include <linux/input-event-codes.h>

namespace rift::nested {

bool Session::paint_quick() {
    int w{},h{}; rift_output_size(&graphics,&w,&h);
    try {
        auto view=rift::eidos::quick_view({w,h},reserve,style,cards,card_ready,feedback,outputs,quick_page,selected_hit,quick_style,settings.ui);
        if(!view || !rift_output_overlay(&graphics,view->pixels.argb.data(),view->box.width,view->box.height,view->box.x,view->box.y))return false;
        hits=std::move(view->hits);quick_box=view->box;quick_page=view->page;
        return true;
    } catch(const std::exception&){return false;}
}

void Session::close_quick() {
    if(!quick)return;
    cancel_key_repeat();
    quick=false;widget_service.show(false); cards.clear();hits.clear();feedback.clear();launcher_opened.reset();
    if(graphics.output)rift_output_overlay(&graphics,nullptr,0,0,0,0);
    focus();pointer.refresh();
}

void Session::open_quick() {
    tray.close_menu();
    if(quick || launcher.visible || !widget_events || !graphics.panel || seat->pointer_state.button_count ||
       wlr_seat_pointer_has_grab(seat) || wlr_seat_keyboard_has_grab(seat))return;
    outputs=false;quick_page=0;selected_hit=-1;card_ready=false;feedback.clear();cards.clear();
    widget_service.snapshot(cards,card_ready,feedback,&quick_style);
    if(!paint_quick())return;
    quick=true;widget_service.show(true);
    launcher_opened=Window::Clock::now();animate_launcher(*launcher_opened);
    if(kb)for(auto k:std::span(kb->keycodes,kb->num_keycodes))if(!pending_mod.contains(k))consumed.insert(k);
    focus();pointer.refresh();
}

void Session::quick_action(rift::eidos::Hit hit) {
    using rift::eidos::Nav;
    switch(hit.nav){
    case Nav::Close:close_quick();return;
    case Nav::Outputs:outputs=true;quick_page=0;break;
    case Nav::Back:outputs=false;quick_page=0;break;
    case Nav::Prev:--quick_page;break;
    case Nav::Next:++quick_page;break;
    case Nav::Run:
        if(!widget_service.activate(hit.command))return;
        feedback=settings.ui.get(rift::UiText::Updating);
        if(outputs){outputs=false;quick_page=0;}
        break;
    }
    selected_hit=-1;if(!paint_quick())close_quick();
}

bool Session::shell_press(double x,double y,uint32_t b) {
    if (notice_press(x,y,b)) return true;
    if (!quick && !launcher.visible && graphics.panel && y>=graphics.panel_y && y<graphics.panel_y+graphics.panel_h) {
        for(const auto& [r,id]:panel_targets.tray) if(x>=r.x && x<r.x+r.width) {
            if(b==BTN_LEFT || b==BTN_RIGHT) {tray_menu_x=int(x);tray.click(id,b==BTN_RIGHT,int(x),int(y)); desktop_bus.arm();}
            return true;
        }
    }
    if(!quick) {
        if(b!=BTN_LEFT || launcher.visible || !graphics.panel || x<0 || x>=graphics.panel_w ||
           y<graphics.panel_y || y>=graphics.panel_y+graphics.panel_h)return false;
        if (auto desk=panel_targets.desk_at(x,y-graphics.panel_y)) {
            workspace_key({*desk,false});
            return true;
        }
        if (!panel_targets.status_at(x,y-graphics.panel_y)) return false;
        open_quick();return true;
    }
    if(b!=BTN_LEFT)return true;
    x-=quick_box.x;y-=quick_box.y;
    if(x<0 || y<0 || x>=quick_box.width || y>=quick_box.height){close_quick();return true;}
    for(const auto& hit:hits){const auto& a=hit.area;if(x>=a.x && y>=a.y && x<a.x+a.width && y<a.y+a.height){
        quick_action(hit);return true;}}
    return true;
}

void Session::quick_key(xkb_keysym_t sym) {
    if(sym==XKB_KEY_Escape){
        if(outputs){outputs=false;quick_page=0;selected_hit=-1;if(!paint_quick())close_quick();}
        else close_quick();
        return;
    }
    if(hits.empty())return;
    if(sym==XKB_KEY_Return || sym==XKB_KEY_KP_Enter || sym==XKB_KEY_space){
        if(selected_hit>=0 && selected_hit<int(hits.size()))quick_action(hits[selected_hit]);
        return;
    }
    bool reverse=sym==XKB_KEY_ISO_Left_Tab || sym==XKB_KEY_Up || sym==XKB_KEY_Left;
    if(!reverse && sym!=XKB_KEY_Tab && sym!=XKB_KEY_Down && sym!=XKB_KEY_Right)return;
    int n=hits.size();
    selected_hit=(selected_hit<0?(reverse?n-1:0):(selected_hit+n+(reverse?-1:1))%n);
    if(!paint_quick())close_quick();
}

int Session::widgets_ready(int, uint32_t, void* data) {
    auto& self = *static_cast<Session*>(data);
    self.status_widgets = self.widget_service.consume();
    self.refresh_status();
    if(self.quick){
        std::vector<rift::eidos::Card> now;bool ready;std::string note;
        rift::eidos::QuickStyle presentation;
        self.widget_service.snapshot(now,ready,note,&presentation);
        if(self.cards!=now || self.card_ready!=ready || self.feedback!=note || self.quick_style!=presentation){
            if (self.outputs && std::ranges::none_of(now,[](const auto& c){return !c.outputs.empty();})) {
                self.outputs=false; self.quick_page=0;
            }
            self.cards=std::move(now);self.card_ready=ready;self.feedback=std::move(note);self.selected_hit=-1;
            self.quick_style=std::move(presentation);
            if(!self.paint_quick())self.close_quick();
        }
    }
    return 0;
}

void Session::refresh_status() {
    widgets=tray.widgets();
    widgets.insert(widgets.end(),status_widgets.begin(),status_widgets.end());
    update_panel(style);
}
bool Session::update_panel(const rift::eidos::Style& candidate) {
    // wl_display_destroy_clients emits unmaps synchronously after the event
    // loop has stopped. No frame can submit a new per-window-count upload.
    if (shutting_down) return true;
    if (!graphics.output) return false;
    int w{}, h{};
    rift_output_size(&graphics, &w, &h);
    rift::eidos::DeskState state{desks.current()};
    for (const auto& win:windows) if (win.mapped) ++state.mapped[win.workspace];
    int ph = std::min(h, candidate.height);
    const int y = candidate.edge == rift::PanelEdge::Top ? 0 : h - ph;
    if (mode().fullscreen || w <= 0 || w > rift::eidos::max_width || ph <= 0) {
        if (graphics.panel) rift_output_panel(&graphics, nullptr, 0, 0, 0);
        if(candidate!=style)toast_dirty=true;
        close_quick(); reserve = {}; style = candidate; paint_notices();
        return true;
    }
    if(candidate!=style)toast_dirty=true;
    const auto* focused = active();
    const auto title = candidate.panel.focus_header && focused && focused->mapped
        ? std::string_view(focused->title) : std::string_view{};
    if (graphics.panel && candidate == style && widgets == painted_widgets && state == painted_desks &&
        keyboard_layout == painted_keyboard_layout && title == painted_title &&
        graphics.panel_w == w && graphics.panel_h == ph && graphics.panel_y == y) return true;
    try {
        rift::eidos::PanelTargets next;
        const auto pixels = rift::eidos::render(w, ph, candidate, state, widgets, &next, keyboard_layout, title);
        if (!rift_output_panel(&graphics, pixels.argb.data(), w, ph, y)) return false;
        panel_targets=next;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "rift: Eidos render: %s\n", e.what());
        return false;
    }
    reserve = {candidate.edge, ph}; style = candidate; painted_desks = state;
    painted_widgets = widgets;
    painted_keyboard_layout = keyboard_layout;
    painted_title = title;
    if (!toast_models.empty() || !tray.menu().empty()) paint_notices();
    return true;
}

bool Session::paint_launcher() {
    int w{}, h{};
    rift_output_size(&graphics, &w, &h);
    const auto box = rift::eidos::launcher_box({w,h},reserve,style);
    if (!box) return false;
    try {
        auto pixels = rift::eidos::render_launcher(box->width,box->height,style,launcher,launch_failed,settings.ui);
        return rift_output_overlay(&graphics,pixels.argb.data(),box->width,box->height,box->x,box->y);
    } catch (const std::exception& e) {
        std::fprintf(stderr,"rift: Eidos launcher: %s\n",e.what());
        return false;
    }
}

bool Session::animate_launcher(Window::Clock::time_point now) {
    if (!launcher_opened) return false;
    const auto& a = style.launcher;
    const double t = a.duration_ms ? std::clamp(std::chrono::duration<double,std::milli>(
        now-*launcher_opened).count()/a.duration_ms, 0., 1.) : 1.;
    double value = t;
    if (a.ease == rift::eidos::Ease::OutCubic) value = 1.-(1.-t)*(1.-t)*(1.-t);
    if (a.ease == rift::eidos::Ease::InOut) value = t*t*(3.-2.*t);
    rift_overlay_opacity(&graphics,static_cast<float>(value));
    if (t >= 1.) launcher_opened.reset();
    return launcher_opened.has_value();
}

int Session::launcher_ready(int, uint32_t, void* data) {
    auto& self=*static_cast<Session*>(data);
    if (self.launcher.consume_snapshot() && self.launcher.visible) {
        if (!self.paint_launcher()) self.close_launcher();
    }
    return 0;
}
void Session::open_launcher() {
    tray.close_menu();
    if (seat->pointer_state.button_count || wlr_seat_pointer_has_grab(seat)) return;
    if (!launcher_events) {
        const int fd=launcher.completion_fd();
        if (fd<0) return;
        launcher_events=wl_event_loop_add_fd(wl_display_get_event_loop(display),fd,WL_EVENT_READABLE,launcher_ready,this);
        if (!launcher_events) return;
    }
    if (!launcher.begin_snapshot()) return;
    launch_failed = false;
    if (!paint_launcher()) {launcher.cancel_snapshot();return;}
    launcher.visible = true;
    launcher_opened = Window::Clock::now();
    animate_launcher(*launcher_opened);
    // Held keys must not be re-sent to the client upon re-entry.
    for (auto k : std::span(kb->keycodes,kb->num_keycodes))
        if (!pending_mod.contains(k)) consumed.insert(k);
    focus();
    pointer.refresh();
}

void Session::close_launcher() {
    if (!launcher.visible) return;
    cancel_key_repeat();
    launcher.visible = false;
    launcher.cancel_snapshot();
    launcher_opened.reset();
    if (graphics.output) rift_output_overlay(&graphics,nullptr,0,0,0,0);
    focus();
    pointer.refresh();
}

void Session::launcher_key(xkb_keysym_t sym, uint32_t code) {
    launch_failed = false;
    switch (sym) {
    case XKB_KEY_Escape: close_launcher(); return;
    case XKB_KEY_Return: case XKB_KEY_KP_Enter: {
        if (launcher.mode()!=rift::eidos::SearchMode::apps) {
            auto text=launcher.copy_value();
            if (text.empty()) break;
            if (rift::copy_text(display,seat,text)) { close_launcher(); return; }
            launch_failed=true;
            break;
        }
        std::string error;
        if (launcher.launch(socket_name,graphics.native,error,settings.qt_disable_window_decoration)) { close_launcher(); return; }
        if (!error.empty()) {
            std::fprintf(stderr,"rift: launcher: %s\n",error.c_str());
            launch_failed = true;
        }
        break;
    }
    case XKB_KEY_Up: launcher.step(-1); break;
    case XKB_KEY_Down: launcher.step(1); break;
    case XKB_KEY_Page_Up: launcher.page(-1); break;
    case XKB_KEY_Page_Down: launcher.page(1); break;
    case XKB_KEY_Home: launcher.jump(false); break;
    case XKB_KEY_End: launcher.jump(true); break;
    case XKB_KEY_BackSpace: launcher.backspace(); break;
    default: {
        const auto mod = wlr_keyboard_get_modifiers(kb);
        if (mod & (WLR_MODIFIER_CTRL | WLR_MODIFIER_ALT | WLR_MODIFIER_LOGO)) return;
        char text[16];
        auto n = xkb_state_key_get_utf8(kb->xkb_state,code+8,text,sizeof text);
        if (n <= 0 || static_cast<std::size_t>(n) >= sizeof text) return;
        launcher.append({text,static_cast<std::size_t>(n)});
        break;
    }
    }
    if (!paint_launcher()) close_launcher();
}

} // namespace rift::nested
