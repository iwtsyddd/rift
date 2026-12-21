#include "pointer.hpp"
#include "hook.hpp"
#include "nested.hpp"
#include "layout.hpp"
#include "theme.hpp"
#include "wallpaper.hpp"
#include "widget_service.hpp"
#include "quick_view.hpp"
#include <linux/input-event-codes.h>
#include "config_file.hpp"
#include "launcher.hpp"
#include "seat_clipboard.hpp"
#include "bindings.hpp"
#include "output.h"
#include "ghost.h"
#include "floating.hpp"
#include <memory>
#include <filesystem>
extern "C" {
#include <wlr/types/wlr_data_device.h>
#include <wlr/types/wlr_subcompositor.h>
#include <wlr/types/wlr_xdg_shell.h>
#include <wlr/types/wlr_xdg_decoration_v1.h>
}
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <bit>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
#include <xkbcommon/xkbcommon-keysyms.h>
#include <cstdio>
#include <list>
#include <string>
#include <type_traits>

namespace {
using rift::Hook;
struct Session;
struct Window {
    Session& session;
    rift::WindowId id;
    std::size_t workspace;
    wlr_xdg_toplevel* top;
    rift_window_scene scene{};
    std::string title, app_id;
    bool mapped{}, floating{}, first_map{true};
    std::optional<rift::Rect> saved_float;
    rift::Rect fit(rift::Rect requested, rift::Rect area) const {
        return rift::fit_float(requested,area,{top->current.min_width,top->current.min_height},
                               {top->current.max_width,top->current.max_height});
    }
    rift::Rect centered_float(rift::Rect area, int offered_width, int offered_height) const;
    using Clock = std::chrono::steady_clock;
    struct Motion {
        Clock::time_point start;
        rift::motion::Track track;
        double time(Clock::time_point now) const {
            return std::clamp(std::chrono::duration<double,std::milli>(now-start).count()/track.ms,0.,1.);
        }
    };
    std::unique_ptr<Motion> opening, retiling, focusing;
    rift::Rect from{}, layout_box{}, displayed{};
    double content_scale = 1;
    bool animate(Clock::time_point now);
    void retile(std::optional<rift::Rect> next, Clock::time_point now, bool animate_layout);
    rift::WindowSpec spec;
    rift::Size max_size{};
    std::optional<rift::Rect> tile;
    Hook gone, commit, map, unmap, set_title, set_app_id, maximize, fullscreen;

    Window(Session& session, rift::WindowId id, std::size_t workspace, wlr_xdg_toplevel* top)
        : session(session), id(id), workspace(workspace), top(top), spec{id} {}
    void on_title(void*) { title = top->title ? top->title : ""; }
    void on_app_id(void*) { app_id = top->app_id ? top->app_id : ""; }
    void request_mode(bool fullscreen);
    void on_maximize(void*) { request_mode(false); }
    void configure_preview();
    void on_fullscreen(void*) { request_mode(true); }
    void attach();
    void place();
    void on_commit(void*);
    void on_map(void*);
    void on_unmap(void*);
    void on_destroy(void*);
};

struct Popup {
    Session& session;
    wlr_xdg_popup* popup;
    Hook commit, gone, tree_gone;
    Popup(Session& s, wlr_xdg_popup* p) : session(s), popup(p) {}
    void on_commit(void*) {
        if (popup->base->initial_commit) wlr_xdg_surface_schedule_configure(popup->base);
    }
    void on_tree_gone(void*) {
        popup->base->data = nullptr;
        tree_gone.reset();
    }
    void on_destroy(void*);
};

// Negotiate SSD with clients such as kitty; Rift's server-side policy is
// a thin outline only. Do not suppress UI that an application draws as actual content.
struct Decoration {
    Session& session;
    wlr_xdg_toplevel_decoration_v1* handle;
    Hook requested, commit, gone;
    void configure(void*) {
        if (handle->toplevel->base->initialized)
            wlr_xdg_toplevel_decoration_v1_set_mode(handle, WLR_XDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE);
    }
    void initial(void*) { if (handle->toplevel->base->initial_commit) configure(nullptr); }
    void destroy(void*);
    Decoration(Session& s, wlr_xdg_toplevel_decoration_v1* d) : session(s), handle(d) {
        requested.connect<&Decoration::configure>(&d->events.request_mode, this);
        commit.connect<&Decoration::initial>(&d->toplevel->base->surface->events.commit, this);
        gone.connect<&Decoration::destroy>(&d->events.destroy, this);
        configure(nullptr);
    }
};

using rift::Action;

struct Session {
    explicit Session(wl_display* d) : display(d) {}
    wl_display* display;
    rift_output graphics{};
    wlr_seat* seat{};
    wlr_keyboard* kb{};
    rift::Pointer pointer;
    std::list<Window> windows; // Stable object addresses and opening order across unmap/remap.
    std::list<Popup> popups;
    std::list<Decoration> decorations;
    rift::WindowId next_id = 1;
    rift::Workspaces<Window> desks;
    using Modes = rift::WindowModes;
    Window*& active() { return desks.here().active; }
    Modes& mode() { return desks.here().mode; }
    bool here(const Window& win) const { return win.workspace == desks.current(); }
    struct Drag { Window* win; rift::Rect box; double x,y; bool resize; };
    std::optional<Drag> drag;
    bool focus_available() const {
        return !drag && !launcher.visible && !quick && !seat->pointer_state.button_count &&
               !wlr_seat_keyboard_has_grab(seat) && !wlr_seat_pointer_has_grab(seat);
    }
    rift::PanelReserve reserve{};
    rift::eidos::Style style;
    struct Closing {
        rift::WindowId id;
        rift_ghost* image;
        Window::Motion motion;
    };
    std::vector<Closing> closing;
    void remove_ghosts(std::optional<rift::WindowId> id = {}) {
        std::erase_if(closing,[&](const Closing& g) {
            if (id && g.id!=*id) return false;
            rift_ghost_end(g.image);
            return true;
        });
    }
    void close_image(Window& win) {
        const auto& t=style.animations.close;
        if (!graphics.output || mode().exclusive() || !win.tile || !t || !t->ms) return;
        auto* image=rift_ghost_begin(&win.scene);
        if (!image) return;
        if (closing.size()>=4) remove_ghosts(closing.front().id);
        closing.push_back({win.id,image,{Window::Clock::now(),*t}});
        rift_schedule_frame(&graphics);
    }
    bool animate_ghosts(Window::Clock::time_point now) {
        std::erase_if(closing,[now](const Closing& g) {
            const auto time=g.motion.time(now);
            if (time>=1) { rift_ghost_end(g.image); return true; }
            const auto p=rift::motion::sample(g.motion.track,time);
            rift_ghost_pose(g.image,p.scale,p.x,p.y,p.opacity);
            return false;
        });
        return !closing.empty();
    }
    rift::eidos::DeskState painted_desks;
    rift::eidos::PanelTargets panel_targets;
    rift::eidos::WidgetService widget_service;
    std::vector<rift::eidos::Widget> widgets, painted_widgets;
    wl_event_source* widget_events{};
    bool quick{},outputs{},card_ready{};
    int quick_page{}, selected_hit=-1;
    std::string feedback;
    std::vector<rift::eidos::Card> cards;
    std::vector<rift::eidos::Hit> hits;
    rift::Rect quick_box{};
    rift::eidos::QuickStyle quick_style;
    bool paint_quick(){
        int w{},h{}; rift_output_size(&graphics,&w,&h);
        try {
            auto view=rift::eidos::quick_view({w,h},reserve,style,cards,card_ready,feedback,outputs,quick_page,selected_hit,quick_style);
            if(!view || !rift_output_overlay(&graphics,view->pixels.argb.data(),view->box.width,view->box.height,view->box.x,view->box.y))return false;
            hits=std::move(view->hits);quick_box=view->box;quick_page=view->page;
            return true;
        } catch(const std::exception&){return false;}
    }
    void close_quick() {
        if(!quick)return;
        quick=false;widget_service.show(false); cards.clear();hits.clear();feedback.clear();launcher_opened.reset();
        if(graphics.output)rift_output_overlay(&graphics,nullptr,0,0,0,0);
        focus();pointer.refresh();
    }
    void open_quick() {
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
    void quick_action(rift::eidos::Hit hit){
        using rift::eidos::Nav;
        switch(hit.nav){
        case Nav::Close:close_quick();return;
        case Nav::Outputs:outputs=true;quick_page=0;break;
        case Nav::Back:outputs=false;quick_page=0;break;
        case Nav::Prev:--quick_page;break;
        case Nav::Next:++quick_page;break;
        case Nav::Run:
            if(!widget_service.activate(hit.command))return;
            feedback="Updating…";
            if(outputs){outputs=false;quick_page=0;}
            break;
        }
        selected_hit=-1;if(!paint_quick())close_quick();
    }
    rift::Rect workarea() {
        int w{},h{}; rift_output_size(&graphics,&w,&h);
        return rift::work_area({w,h},reserve);
    }
    bool toggle_floating() {
        Window* win=active();
        if (!win || !win->mapped || !here(*win) || !focus_available() || mode().exclusive()) return false;
        const auto area=workarea();
        if (!area.width || !area.height) return false;
        if (!win->floating && !win->saved_float)
            win->saved_float=win->centered_float(area,win->tile ? win->tile->width : 0,
                                                win->tile ? win->tile->height : 0);
        win->floating=!win->floating;
        win->opening.reset(); win->retiling.reset(); win->focusing.reset();
        rift_window_stack(&win->scene,win->floating);
        arrange(); pointer.refresh();
        return true;
    }
    bool start_drag(double x,double y,uint32_t button) {
        if (!kb || !focus_available() || mode().exclusive() ||
            (button!=BTN_LEFT && button!=BTN_RIGHT) ||
            (wlr_keyboard_get_modifiers(kb) & ~(WLR_MODIFIER_CAPS|WLR_MODIFIER_MOD2))!=binding_mod) return false;
        auto* win=owner(rift_surface_at(&graphics,x,y));
        if (!win || !here(*win) || !win->mapped || !win->floating || !win->tile) return false;
        select(win);
        modifier_used=true;
        drag=Drag{win,*win->tile,x,y,button==BTN_RIGHT};
        return true;
    }
    void drag_motion(double x,double y) {
        if (!drag) return;
        auto& d=*drag;
        auto r=d.box;
        const int dx=std::lround(x-d.x),dy=std::lround(y-d.y);
        if (d.resize) { r.width+=dx; r.height+=dy; }
        else { r.x+=dx; r.y+=dy; }
        auto area=workarea();
        if(d.resize) { area.width-=r.x-area.x; area.height-=r.y-area.y; area.x=r.x; area.y=r.y; }
        r=d.win->fit(r,area);
        if (r.width && r.height && r!=d.win->tile) { d.win->saved_float=r; arrange(); }
    }
    bool shell_press(double x,double y,uint32_t b){
        if(!quick) {
            if(b!=BTN_LEFT || launcher.visible || !graphics.panel || x<0 || x>=graphics.panel_w ||
               y<graphics.panel_y || y>=graphics.panel_y+graphics.panel_h)return false;
            if (auto desk=panel_targets.desk_at(x,y-graphics.panel_y)) {
                workspace_key({*desk,false});
                return true;
            }
            if (x<panel_targets.status_left) return false;
            open_quick();return true;
        }
        if(b!=BTN_LEFT)return true;
        x-=quick_box.x;y-=quick_box.y;
        if(x<0 || y<0 || x>=quick_box.width || y>=quick_box.height){close_quick();return true;}
        for(const auto& hit:hits){const auto& a=hit.area;if(x>=a.x && y>=a.y && x<a.x+a.width && y<a.y+a.height){
            quick_action(hit);return true;}}
        return true;
    }
    void quick_key(xkb_keysym_t sym){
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
    static int widgets_ready(int, uint32_t, void* data) {
        auto& self = *static_cast<Session*>(data);
        self.widgets = self.widget_service.consume();
        self.update_panel(self.style);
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
    // Update the pixels and their exclusive area in the same event-loop turn.
    bool update_panel(const rift::eidos::Style& candidate) {
        if (!graphics.output) return false;
        int w{}, h{};
        rift_output_size(&graphics, &w, &h);
        rift::eidos::DeskState state{desks.current()};
        for (const auto& win:windows) if (win.mapped) ++state.mapped[win.workspace];
        int ph = std::min(h, candidate.height);
        const int y = candidate.edge == rift::PanelEdge::Top ? 0 : h - ph;
        if (mode().fullscreen || w <= 0 || w > rift::eidos::max_width || ph <= 0) {
            if (graphics.panel) rift_output_panel(&graphics, nullptr, 0, 0, 0);
            close_quick(); reserve = {}; style = candidate;
            return true;
        }
        if (graphics.panel && candidate == style && widgets == painted_widgets && state == painted_desks &&
            graphics.panel_w == w && graphics.panel_h == ph && graphics.panel_y == y) return true;
        try {
            rift::eidos::PanelTargets next;
            const auto pixels = rift::eidos::render(w, ph, candidate, state, widgets, &next);
            if (!rift_output_panel(&graphics, pixels.argb.data(), w, ph, y)) return false;
            panel_targets=next;
        } catch (const std::exception& e) {
            std::fprintf(stderr, "rift: Eidos render: %s\n", e.what());
            return false;
        }
        reserve = {candidate.edge, ph}; style = candidate; painted_desks = state;
        painted_widgets = widgets;
        return true;
    }
    Hook input, keyboard_gone, key, mods;
    Hook new_top, new_popup, new_decoration, request_selection;
    void set_selection(void* data) {
        // wlroots checked the requesting seat client and serial before emitting this event.
        auto* e=static_cast<wlr_seat_request_set_selection_event*>(data);
        wlr_seat_set_selection(seat,e->source,e->serial);
    }
    Hook frame, resize, output_gone, backend_gone;
    std::string socket_name;
    wl_event_source* child_signal{};
    std::vector<pid_t> children;
    rift::Bindings bindings;
    rift::eidos::Launcher launcher;
    bool launch_failed = false;
    uint32_t binding_mod = WLR_MODIFIER_LOGO;
    std::set<uint32_t> consumed;
    // Delay the binding modifier until we know whether this is a WM shortcut.
    // Ordinary modified keys and standalone modifier taps still reach clients.
    std::map<uint32_t, uint32_t> pending_mod;
    bool modifier_used{}, pass_modifier{};
    bool ok = true;

    void load_bindings(bool startup) {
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
    bool paint_launcher() {
        int w{}, h{};
        rift_output_size(&graphics, &w, &h);
        const auto box = rift::eidos::launcher_box({w,h},reserve,style);
        if (!box) return false;
        try {
            auto pixels = rift::eidos::render_launcher(box->width,box->height,style,launcher,launch_failed);
            return rift_output_overlay(&graphics,pixels.argb.data(),box->width,box->height,box->x,box->y);
        } catch (const std::exception& e) {
            std::fprintf(stderr,"rift: Eidos launcher: %s\n",e.what());
            return false;
        }
    }
    std::optional<Window::Clock::time_point> launcher_opened;
    bool animate_launcher(Window::Clock::time_point now) {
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
    void open_launcher() {
        if (seat->pointer_state.button_count || wlr_seat_pointer_has_grab(seat)) return;
        launcher.snapshot();
        launch_failed = false;
        if (!paint_launcher()) return;
        launcher.visible = true;
        launcher_opened = Window::Clock::now();
        animate_launcher(*launcher_opened);
        // Held keys must not be re-sent to the client upon re-entry.
        for (auto k : std::span(kb->keycodes,kb->num_keycodes))
            if (!pending_mod.contains(k)) consumed.insert(k);
        focus();
        pointer.refresh();
    }
    void close_launcher() {
        if (!launcher.visible) return;
        launcher.visible = false;
        launcher_opened.reset();
        if (graphics.output) rift_output_overlay(&graphics,nullptr,0,0,0,0);
        focus();
        pointer.refresh();
    }
    void launcher_key(xkb_keysym_t sym, uint32_t code) {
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
            if (launcher.launch(socket_name,error)) { close_launcher(); return; }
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
    void reload_theme(bool startup = false) {
        auto path = rift::eidos::theme_path();
        rift::eidos::Style next;
        std::string error;
        if (!rift::eidos::load_theme(path, next, error)) {
            if (!startup || std::getenv("RIFT_STYLE") || std::getenv("RIFT_THEME") || error != std::strerror(ENOENT))
                std::fprintf(stderr, "rift: Eidos theme unchanged: %s\n", error.c_str());
            return;
        }
        std::unique_ptr<wlr_texture,decltype(&rift_wallpaper_destroy)> wallpaper(nullptr,rift_wallpaper_destroy);
        bool opaque = false;
        if (!next.wallpaper.path.empty()) {
            try {
                auto file = std::filesystem::path(path).parent_path() / next.wallpaper.path;
                auto image = rift::eidos::load_wallpaper(file.string(),error);
                if (!image) {
                    std::fprintf(stderr,"rift: Eidos theme unchanged: wallpaper: %s\n",error.c_str());
                    return;
                }
                opaque = cairo_image_surface_get_format(image.get()) == CAIRO_FORMAT_RGB24;
                wallpaper.reset(rift_wallpaper_upload(&graphics,cairo_image_surface_get_data(image.get()),
                    cairo_image_surface_get_width(image.get()),cairo_image_surface_get_height(image.get()),
                    cairo_image_surface_get_stride(image.get()),opaque));
                if (!wallpaper) {
                    std::fputs("rift: Eidos theme unchanged: cannot upload wallpaper texture\n",stderr);
                    return;
                }
            } catch (const std::exception& e) {
                std::fprintf(stderr,"rift: Eidos theme unchanged: wallpaper: %s\n",e.what());
                return;
            }
        }
#ifndef RIFT_HAS_EFFECTS
        if (!next.effect.empty())
            std::fputs("rift: GLSL effect skipped: this build lacks optional EGL/GLES2 support\n", stderr);
#else
        std::optional<std::string> effect;
        if (!next.effect.empty()) {
            auto file = std::filesystem::path(path).parent_path() / next.effect;
            effect = rift::read_config(file.string(),error);
            if (!effect || effect->empty() || effect->find(char(0))!=effect->npos) {
                std::fprintf(stderr,"rift: Eidos theme unchanged: GLSL file: %s\n",
                             effect ? "empty or NUL-containing file" : error.c_str());
                return;
            }
        }
        // Prepare the renderer resources before publishing any theme fields.
        // Only the rare panel upload failure needs to restore the prior shader.
        std::string previous=graphics.effect_source ? graphics.effect_source : "";
        const char* detail=nullptr;
        if (!rift_output_effect(&graphics,effect ? effect->c_str() : nullptr,&detail)) {
            std::fprintf(stderr,"rift: Eidos theme unchanged: GLSL: %s\n",detail);
            return;
        }
#endif
        if (!update_panel(next)) {
#ifdef RIFT_HAS_EFFECTS
            if (!rift_output_effect(&graphics,previous.empty() ? nullptr : previous.c_str(),&detail))
                std::fprintf(stderr,"rift: could not restore previous GLSL: %s\n",detail);
#endif
            std::fputs("rift: Eidos theme upload failed\n", stderr);
            return;
        }
        rift_output_wallpaper(&graphics,wallpaper.release(),next.wallpaper.color,opaque);
        arrange();
        if(quick && !paint_quick())close_quick();
        if (launcher.visible) {
            if (!paint_launcher()) close_launcher();
            else { launcher_opened.reset(); rift_overlay_opacity(&graphics,1.f); }
        }
        focus();
        pointer.refresh();
    }
    void spawn_command(const rift::Argv& command) {
        const char* exe = command.front().c_str();
        std::vector<char*> argv;
        for (const auto& a : command) argv.push_back(const_cast<char*>(a.c_str()));
        argv.push_back(nullptr);
        std::string display_var = "WAYLAND_DISPLAY=" + socket_name;
        std::vector<char*> env;
        for (auto v = environ; *v; ++v) {
            std::string_view item(*v);
            if (!item.starts_with("WAYLAND_DISPLAY=") && !item.starts_with("WAYLAND_SOCKET=") &&
                !item.starts_with("DISPLAY=") && !item.starts_with("XDG_ACTIVATION_TOKEN=") &&
                !item.starts_with("DESKTOP_STARTUP_ID=")) env.push_back(*v);
        }
        env.push_back(display_var.data());
        env.push_back(nullptr);
        // Wayland's signal sources block signals in the compositor thread.
        posix_spawnattr_t attr;
        int err = posix_spawnattr_init(&attr);
        if (!err) {
            sigset_t empty;
            sigemptyset(&empty);
            err = posix_spawnattr_setsigmask(&attr, &empty);
            if (!err) err = posix_spawnattr_setflags(&attr, POSIX_SPAWN_SETSIGMASK);
            pid_t pid{};
            if (!err) err = posix_spawnp(&pid, exe, nullptr, &attr, argv.data(), env.data());
            if (!err) children.push_back(pid);
            posix_spawnattr_destroy(&attr);
        }
        if (err) std::fprintf(stderr, "rift: cannot launch %s: %s\n", exe, std::strerror(err));
    }
    static int reap(int, void* data) {
        auto& self = *static_cast<Session*>(data);
        std::erase_if(self.children, [](pid_t pid) { return waitpid(pid, nullptr, WNOHANG) == pid; });
        return 0;
    }
    Window* neighbor(Window* from, bool forward) {
        auto it = std::find_if(windows.begin(), windows.end(), [from](Window& w){ return &w == from; });
        for (size_t n = 0; n < windows.size(); ++n) {
            if (forward) {
                if (it != windows.end()) ++it;
                if (it == windows.end()) it = windows.begin();
            } else {
                if (it == windows.begin()) it = windows.end();
                --it;
            }
            if (it->mapped && it->workspace == (from ? from->workspace : desks.current())) return &*it;
        }
        return nullptr;
    }
    void select(Window* win) {
        if (!win || !here(*win) || !win->mapped || active() == win) return;
        if (mode().exclusive() && !focus_available()) return;
        mode() = {}; // Explicitly selecting a different window leaves both modes.
        active() = win;
        if (win->floating) rift_window_stack(&win->scene,true);
        arrange(); // Only alters geometry when the minimum-size fallback requires it.
        focus();
    }
    Window* owner(wlr_surface* hit) {
        while (hit) {
            auto* root = wlr_surface_get_root_surface(hit);
            auto* xdg = root ? wlr_xdg_surface_try_from_wlr_surface(root) : nullptr;
            if (!xdg) return nullptr;
            if (xdg->role == WLR_XDG_SURFACE_ROLE_POPUP && xdg->popup) {
                hit = xdg->popup->parent;
                continue;
            }
            for (auto& win : windows)
                if (win.top->base == xdg) return &win;
            break;
        }
        return nullptr;
    }
    void select_surface(wlr_surface* hit) { select(owner(hit)); }

    void workspace_key(rift::WorkspaceCommand command) {
        if (!focus_available()) return; // Modal shell, buttons and client grabs own the seat.
        const bool changed = command.send
            ? desks.send_to(command.index, active() ? neighbor(active(),true) : nullptr)
            : desks.switch_to(command.index);
        if (!changed) return;
        remove_ghosts(); // Closing snapshots have no scene parent to hide with a window.
        arrange();
        focus();
        pointer.refresh(); // Re-hit-test even a stationary cursor, without hover activation.
    }
    void perform(Action cmd) {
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
    std::optional<rift::Bindings::Target> binding(uint32_t code, xkb_keysym_t sym) const {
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
    wlr_keyboard_modifiers visible_mods() const {
        auto m = kb->modifiers;
        const auto index = kb->mod_indexes[std::countr_zero(binding_mod)];
        if (!pass_modifier && !wlr_seat_keyboard_has_grab(seat) && index < 32) {
            const auto mask = ~(uint32_t{1} << index);
            m.depressed &= mask;
            m.latched &= mask;
        }
        return m;
    }
    void publish_modifier() {
        for (const auto& [code, time] : pending_mod)
            wlr_seat_keyboard_notify_key(seat, time, code, WL_KEYBOARD_KEY_STATE_PRESSED);
        pending_mod.clear();
        pass_modifier = true;
        auto m = visible_mods();
        wlr_seat_keyboard_notify_modifiers(seat, &m);
    }

    void publish_for_mouse() {
        if (kb && !pass_modifier && (!pending_mod.empty() || (wlr_keyboard_get_modifiers(kb) & binding_mod)))
            publish_modifier();
    }
    void fail(const char* message) {
        std::fprintf(stderr, "rift: %s\n", message);
        ok = false;
        wl_display_terminate(display);
    }
    void focus() {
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
    void on_key(void* p) {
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
    void on_modifiers(void*) {
        if (!(wlr_keyboard_get_modifiers(kb) & binding_mod) && pending_mod.empty()) {
            modifier_used = false;
            pass_modifier = false;
        }
        auto m = visible_mods();
        if (!launcher.visible && !quick) wlr_seat_keyboard_notify_modifiers(seat, &m);
    }
    void on_keyboard_gone(void*) {
        drag.reset();
        keyboard_gone.reset(); key.reset(); mods.reset();
        kb = nullptr;
        consumed.clear(); pending_mod.clear(); modifier_used = pass_modifier = false;
        close_launcher();close_quick();
        wlr_seat_set_keyboard(seat, nullptr);
        wlr_seat_set_capabilities(seat, seat->capabilities & ~WL_SEAT_CAPABILITY_KEYBOARD);
    }
    void on_input(void* p) {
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
    // A first configure can offer a tile, but cannot take space/focus from a
    // real client until the newcomer commits content and maps.
    std::vector<rift::Placement> placements(Window* preview, Modes view) {
        int width = 0, height = 0;
        if (graphics.output) rift_output_size(&graphics, &width, &height);
        // Preview an ordinary tile for a not-yet-mapped client; it must
        // never hide the panel or the current owner just by asking for a size.
        const Window* selected = preview ? preview : active();
        const bool exclusive=view.exclusive() && selected;
        const auto area=rift::work_area({width,height}, view.fullscreen ? rift::PanelReserve{} : reserve);
        std::vector<rift::WindowSpec> tiled;
        std::vector<rift::Placement> result;
        for (auto& win : windows) {
            if (win.workspace!=(preview ? preview->workspace : desks.current()) || (!win.mapped && &win!=preview)) continue;
            std::optional<rift::Rect> rect;
            if (exclusive) {
                if (&win==selected && area.width>0 && area.height>0) rect=area;
            } else if (win.floating) {
                if (area.width>0 && area.height>0) {
                    if (!win.saved_float)
                        win.saved_float=win.centered_float(area,win.top->scheduled.width,win.top->scheduled.height);
                    rect=win.fit(*win.saved_float,area);
                }
            } else tiled.push_back(win.spec);
            result.push_back({win.id,rect});
        }
        if (exclusive) return result;
        auto tiles=rift::tile_layout({width,height},reserve,tiled,selected ? std::optional{selected->id} : std::nullopt);
        auto it=tiles.begin();
        for (auto& p : result) if (it!=tiles.end() && it->id==p.id) p.rect=(it++)->rect;
        return result;
    }
    void arrange(bool animate_layout = false) {
        rift_output_wallpaper_hidden(&graphics,mode().fullscreen);
        if (!update_panel(style) && graphics.output) std::fputs("rift: Eidos panel update failed\n", stderr);
        if (mode().exclusive() || !style.animations.close || !style.animations.close->ms) remove_ghosts();
        auto layout = placements(nullptr, mode());
        auto it = layout.begin();
        const auto now = Window::Clock::now();
        for (auto& win : windows) {
            if (!win.mapped) continue;
            const auto next = here(win) ? (it++)->rect : std::nullopt;
            const auto& slot = desks.at(win.workspace);
            const bool full = slot.active == &win && slot.mode.fullscreen;
            const bool max = slot.active == &win && slot.mode.maximized && !full;
            if (win.top->scheduled.maximized != max)
                wlr_xdg_toplevel_set_maximized(win.top, max);
            if (win.top->scheduled.fullscreen != full)
                wlr_xdg_toplevel_set_fullscreen(win.top, full);
            rift_ghost_enable(&win.scene, !mode().exclusive() && next && style.animations.close && style.animations.close->ms);
            if (full || max) {
                const bool animating = win.opening || win.retiling || win.focusing;
                win.focusing.reset();
                win.opening.reset();
                win.retiling.reset();
                if (animating && next == win.tile) win.animate(now);
            }
            if (next != win.tile) {
                win.retile(next, now, animate_layout && !win.floating && !full && !max);
                if (next && (next->width != win.top->scheduled.width ||
                             next->height != win.top->scheduled.height))
                    wlr_xdg_toplevel_set_size(win.top, next->width, next->height);
            }
            const bool activated = active() == &win;
            rift_window_style(&win.scene, full || max, style.border_width, activated ? style.border_active : style.border_inactive);
            if (win.top->scheduled.activated != activated) {
                wlr_xdg_toplevel_set_activated(win.top, activated);
                const auto& t=style.animations.focus;
                if (activated && !win.opening && !mode().exclusive() && next && t && t->ms) {
                    win.focusing=std::make_unique<Window::Motion>(Window::Motion{now,*t});
                    rift_schedule_frame(&graphics);
                } else if (win.focusing) {
                    win.focusing.reset();
                    win.animate(now);
                }
            }
        }
    }
    void on_decoration(void* p) { decorations.emplace_back(*this, static_cast<wlr_xdg_toplevel_decoration_v1*>(p)); }
    void on_top(void* p) {
        auto* top = static_cast<wlr_xdg_toplevel*>(p);
        auto* parent = top->parent ? owner(top->parent->base->surface) : nullptr;
        auto& win = windows.emplace_back(*this, next_id++, parent ? parent->workspace : desks.current(), top);
        win.attach();
    }
    void on_popup(void* p) {
        auto* popup = static_cast<wlr_xdg_popup*>(p);
        auto* parent = popup->parent ? wlr_xdg_surface_try_from_wlr_surface(popup->parent) : nullptr;
        auto* win = owner(popup->parent);
        if (!parent || !parent->data || !win || !here(*win)) { wlr_xdg_popup_destroy(popup); return; }
        auto* tree = rift_popup_create(static_cast<wlr_scene_tree*>(parent->data), popup->base);
        if (!tree) { fail("cannot create popup scene"); return; }
        auto& child = popups.emplace_back(*this, popup);
        popup->base->data = tree; // A nested popup can find this parent's geometry origin.
        child.tree_gone.connect<&Popup::on_tree_gone>(rift_tree_destroy_signal(tree), &child);
        child.gone.connect<&Popup::on_destroy>(&popup->events.destroy, &child);
        child.commit.connect<&Popup::on_commit>(&popup->base->surface->events.commit, &child);
    }
    void on_frame(void*) {
        const auto now = Window::Clock::now();
        bool again = animate_launcher(now);
        again |= animate_ghosts(now);
        for (auto& win : windows) again |= win.animate(now);
        if (!rift_output_frame(&graphics)) { fail("cannot present nested frame"); return; }
        pointer.refresh();
        if (again) rift_schedule_frame(&graphics);
    }
    void on_resize(void* p) {
        drag.reset();
        if (!rift_output_resize(&graphics, p)) { fail("parent resize failed"); return; }
        arrange();
        if(quick && !paint_quick())close_quick();
        if (launcher.visible && !paint_launcher()) close_launcher();
        focus();
    }
    void on_output_gone(void*) {
        pointer.stop();
        frame.reset(); resize.reset(); output_gone.reset(); graphics.output = nullptr;
        wl_display_terminate(display);
    }
    void on_backend_gone(void*) {
        pointer.stop();
        input.reset(); backend_gone.reset(); graphics.backend = nullptr;
        wl_display_terminate(display);
    }
    bool run(std::string_view socket) {
        socket_name = socket;
        load_bindings(true);
        if (const char* mod = std::getenv("RIFT_MOD")) {
            if (std::string_view(mod) == "alt") binding_mod = WLR_MODIFIER_ALT;
            else if (std::string_view(mod) == "super") binding_mod = WLR_MODIFIER_LOGO;
            else { std::fputs("rift: RIFT_MOD must be super or alt\n", stderr); return false; }
        }
        child_signal = wl_event_loop_add_signal(wl_display_get_event_loop(display), SIGCHLD, reap, this);
        if (!child_signal) return false;
        if (!rift_output_init(&graphics, display)) return false;
        backend_gone.connect<&Session::on_backend_gone>(graphics.backend_destroy, this);
        auto* shell = wlr_xdg_shell_create(display, 3);
        seat = wlr_seat_create(display, "rift-seat");
        auto* dm = wlr_xdg_decoration_manager_v1_create(display);
        if (!shell || !seat || !dm || !wlr_compositor_create(display, 6, graphics.renderer) ||
            !wlr_subcompositor_create(display) || !wlr_data_device_manager_create(display)) return false;
        request_selection.connect<&Session::set_selection>(&seat->events.request_set_selection,this);
        new_decoration.connect<&Session::on_decoration>(&dm->events.new_toplevel_decoration, this);
        new_top.connect<&Session::on_top>(&shell->events.new_toplevel, this);
        new_popup.connect<&Session::on_popup>(&shell->events.new_popup, this);
        input.connect<&Session::on_input>(graphics.input, this);
        if (!rift_output_start(&graphics, display)) return false;
        if (!update_panel(style)) return false;
        reload_theme(true);
        const char* trust = std::getenv("RIFT_TRUST_PYTHON_WIDGETS");
        if (widget_service.start(rift::config_path("widgets.lua"),"/sys/class",trust && std::string_view(trust)=="1"))
            widget_events = wl_event_loop_add_fd(wl_display_get_event_loop(display),widget_service.fd(),
                                                WL_EVENT_READABLE,widgets_ready,this);
        if (!widget_events) std::fputs("rift: status widgets unavailable\n",stderr);
        frame.connect<&Session::on_frame>(graphics.frame, this);
        resize.connect<&Session::on_resize>(graphics.request_state, this);
        output_gone.connect<&Session::on_output_gone>(graphics.destroy, this);
        if (!pointer.start(display, seat, &graphics,
                           [this](double x,double y,uint32_t b){return start_drag(x,y,b);},
                           [this](double x,double y){drag_motion(x,y);}, [this]{drag.reset();},
                           [this](double x,double y,uint32_t b){return shell_press(x,y,b);},
                           [this]{ publish_for_mouse(); },
                           [this](wlr_surface* s){ if (!launcher.visible && !quick) select_surface(s); },
                           [this](wlr_surface* s){
                               if (bindings.focus_follows_mouse && focus_available()) select_surface(s);
                           })) return false;
        std::printf("WAYLAND_DISPLAY=%.*s\n", static_cast<int>(socket.size()), socket.data());
        std::fflush(stdout);
        wl_display_run(display);
        return ok;
    }
    ~Session() {
        if (widget_events) wl_event_source_remove(widget_events);
        if (child_signal) wl_event_source_remove(child_signal);
        pointer.stop();
        wl_display_destroy_clients(display);
        // Tear down the server-owned graphics while callback storage still exists.
        remove_ghosts();
        rift_output_finish(&graphics);
    }
};

void Decoration::destroy(void*) {
    session.decorations.remove_if([this](Decoration& other) { return &other == this; });
}

void Window::attach() {
    auto* xdg = top->base;
    gone.connect<&Window::on_destroy>(&top->events.destroy, this);
    if (!rift_window_create(&session.graphics, xdg, &scene)) {
        session.fail("cannot create window scene");
        return;
    }
    xdg->data = scene.root;
    map.connect<&Window::on_map>(&xdg->surface->events.map, this);
    unmap.connect<&Window::on_unmap>(&xdg->surface->events.unmap, this);
    commit.connect<&Window::on_commit>(&xdg->surface->events.commit, this);
    set_title.connect<&Window::on_title>(&top->events.set_title, this);
    set_app_id.connect<&Window::on_app_id>(&top->events.set_app_id, this);
    maximize.connect<&Window::on_maximize>(&top->events.request_maximize, this);
    fullscreen.connect<&Window::on_fullscreen>(&top->events.request_fullscreen, this);
    on_title(nullptr);
    on_app_id(nullptr);
}
static rift::Rect between(rift::Rect a, rift::Rect b, double remaining) {
    auto edge = [remaining](int x, int y) { return static_cast<int>(std::lround(std::lerp(y, x, remaining))); };
    const int x = edge(a.x,b.x), y = edge(a.y,b.y);
    return {x,y,std::max(1,edge(a.x+a.width,b.x+b.width)-x),
                std::max(1,edge(a.y+a.height,b.y+b.height)-y)};
}
bool Window::animate(Clock::time_point now) {
    if (!tile) return false;
    const auto old = displayed, old_layout = layout_box;
    const auto old_scale = content_scale;
    layout_box = *tile;
    const auto pose = [now](std::unique_ptr<Motion>& m) -> rift::motion::Pose {
        if (!m) return {};
        const double t=m->time(now);
        if (t>=1) { m.reset(); return {}; }
        return rift::motion::sample(m->track,t);
    };
    const auto layout_pose=pose(retiling);
    if (retiling) layout_box=between(from,*tile,1-layout_pose.progress);
    const auto show=pose(opening), focus=pose(focusing);
    displayed=rift::motion::transform(layout_box,layout_pose);
    displayed=rift::motion::transform(displayed,show);
    displayed=rift::motion::transform(displayed,focus);
    // A single phase drives the optional cached shader atlas. On overlap,
    // map/open wins over layout and gain-of-focus; idle is the last cell.
    const Motion* phase=opening ? opening.get() : retiling ? retiling.get() : focusing.get();
    rift_window_effect_phase(&scene,phase ? static_cast<float>(phase->time(now)) : 1.f);
    const float opacity=layout_pose.opacity*show.opacity*focus.opacity;
    // Tile geometry is a moving clip, not a resampling transform. Only
    // explicit visual zoom (open, focus or custom retile) scales the content.
    content_scale = layout_pose.scale * show.scale * focus.scale;
    if (old != displayed || old_layout != layout_box || old_scale != content_scale) place();
    rift_window_opacity(&scene, opacity);
    return opening || retiling || focusing;
}
void Window::retile(std::optional<rift::Rect> next, Clock::time_point now, bool animate_layout) {
    auto track = *rift::motion::preset(rift::motion::Event::Retile,"glide");
    track.ms=session.style.layout_duration_ms;
    if (session.style.animations.retile) track=*session.style.animations.retile;
    if (tile && next && animate_layout && track.ms) {
        from = layout_box;
        retiling = std::make_unique<Motion>(Motion{now,track});
    } else retiling.reset();
    tile = next;
    animate(now);
    place();
}
void Window::place() {
    const auto target = tile.value_or(rift::Rect{});
    const auto& geo = top->base->geometry;
    if (tile && session.mode().exclusive() && session.active() == this && geo.width > 0 && geo.height > 0) {
        // XDG allows a fixed-size client not to fill the output. Center the
        // real content without stretching or forwarding clicks
        // in the letterbox. The same geometry drives popup origins and hits.
        const int w = std::min(target.width, geo.width), h = std::min(target.height, geo.height);
        const int x = target.x + (target.width-w)/2, y = target.y + (target.height-h)/2;
        rift_window_place(&scene, top->base, true, x, y, w, h, x, y, w, h, 1);
        return;
    }
    if (floating && tile && !session.mode().exclusive() && geo.width>0 && geo.height>0) {
        // Old buffers stay at their native scale during configure/ack/commit.
        const int w=std::min(geo.width,target.width),h=std::min(geo.height,target.height);
        rift_window_place(&scene,top->base,true,target.x,target.y,w,h,target.x,target.y,w,h,1);
        return;
    }
    // Render only committed geometry. If the last buffer is smaller than
    // the moving clip, the uncovered part stays empty and can't receive
    // clicks; a newly committed oversized buffer is simply cropped.
    const int w = std::min(layout_box.width, geo.width);
    const int h = std::min(layout_box.height, geo.height);
    const auto& r = displayed;
    rift_window_place(&scene, top->base, tile.has_value(), target.x, target.y, w, h,
                      r.x, r.y, r.width, r.height, content_scale);
}
rift::Rect Window::centered_float(rift::Rect area, int offered_width, int offered_height) const {
    const auto& g=top->base->geometry;
    const auto natural=[](int size,int offered,int extent) {
        return size>0 && size!=offered ? size : std::max(1,extent*2/3);
    };
    auto r=fit({0,0,natural(g.width,offered_width,area.width),
                   natural(g.height,offered_height,area.height)},area);
    r.x=area.x+(area.width-r.width)/2;
    r.y=area.y+(area.height-r.height)/2;
    return r;
}
void Window::configure_preview() {
    const bool allowed = session.here(*this) && !session.mode().exclusive() && session.focus_available();
    const bool full = allowed && top->requested.fullscreen;
    const bool max = allowed && top->requested.maximized && !full;
    wlr_xdg_toplevel_set_maximized(top, max);
    wlr_xdg_toplevel_set_fullscreen(top, full);
    if (!full && !max && first_map && session.bindings.starts_floating(app_id)) {
        // Ask for the client's own logical size instead of a tile-sized first buffer.
        wlr_xdg_toplevel_set_size(top,0,0);
        return;
    }
    for (const auto& p : session.placements(this, {.maximized=max, .fullscreen=full})) {
        if (p.id == id) wlr_xdg_toplevel_set_size(top, p.rect ? p.rect->width : 0, p.rect ? p.rect->height : 0);
    }
}
void Window::request_mode(bool fullscreen) {
    if (!top->base->initialized) return; // handled on initial_commit
    if (!mapped) configure_preview();
    else {
        const bool requested = fullscreen ? top->requested.fullscreen : top->requested.maximized;
        auto& slot=session.desks.at(workspace);
        if (slot.active == this && (!requested || (session.here(*this) && session.focus_available()))) {
            (fullscreen ? slot.mode.fullscreen : slot.mode.maximized) = requested;
            session.arrange();
            session.pointer.refresh();
        }
    }
    // Even a duplicate or denied request is acknowledged with the actual state.
    wlr_xdg_surface_schedule_configure(top->base);
}
void Window::on_commit(void*) {
    const bool min_changed = spec.min_width != top->current.min_width ||
                             spec.min_height != top->current.min_height;
    spec = {id, top->current.min_width, top->current.min_height};
    const bool max_changed=max_size.width!=top->current.max_width || max_size.height!=top->current.max_height;
    max_size={top->current.max_width,top->current.max_height};
    if (top->base->initial_commit) {
        configure_preview();
        // Also send an initial configure for an empty work area.
        wlr_xdg_surface_schedule_configure(top->base);
    } else if (mapped) {
        if (min_changed || (floating && max_changed)) session.arrange();
        // Window geometry may change on commit even when tile size did not.
        // ACK alone does not reach this path or replace the displayed buffer.
        place();
    }
}
void Window::on_map(void*) {
    if (first_map) {
        floating=session.bindings.starts_floating(app_id);
        first_map=false;
    }
    mapped = true;
    rift_window_stack(&scene,floating);
    session.remove_ghosts(id); // a rapid remap must not render both images
    auto track=*rift::motion::preset(rift::motion::Event::Open,"pop");
    track.ms=session.style.open_duration_ms;
    track.keys[0].pose.opacity=session.style.open_mode==rift::eidos::OpenMode::Scale ? 1 : .18;
    track.keys[0].pose.scale=session.style.open_mode==rift::eidos::OpenMode::Fade ? 1 : .62;
    if (session.style.animations.open) track=*session.style.animations.open;
    if (track.ms) opening=std::make_unique<Motion>(Motion{Clock::now(),track});
    else rift_window_opacity(&scene, 1.f);
    if (!session.here(*this)) {
        auto& slot = session.desks.at(workspace);
        if (!slot.active) slot.active = this; // Map/remap on the original workspace without stealing focus.
        opening.reset();
    } else if (!session.mode().exclusive() && (!session.active() || session.focus_available())) {
        session.active() = this;
        if (session.focus_available()) {
            session.mode().fullscreen = top->scheduled.fullscreen;
            session.mode().maximized = top->scheduled.maximized ||
                                     (session.mode().fullscreen && top->requested.maximized);
        }
    }
    session.arrange(true);
    session.focus();
}
void Window::on_unmap(void*) {
    if (session.drag && session.drag->win==this) session.drag.reset();
    session.close_image(*this);
    rift_ghost_enable(&scene,false);
    focusing.reset();
    mapped = false;
    opening.reset();
    retiling.reset();
    tile.reset();
    place();
    session.desks.forget(*this, session.neighbor(this, true));
    session.arrange(true);
    session.focus();
}
void Window::on_destroy(void*) {
    if (mapped) on_unmap(nullptr);
    top->base->data = nullptr;
    rift_window_destroy(&scene);
    auto& ws = session.windows;
    ws.erase(std::find_if(ws.begin(), ws.end(), [this](const Window& w) { return &w == this; }));
}
void Popup::on_destroy(void*) {
    popup->base->data = nullptr;
    auto& ps = session.popups;
    ps.erase(std::find_if(ps.begin(), ps.end(), [this](const Popup& p) { return &p == this; }));
}

}

bool rift::run_nested(wl_display* server, const char*, std::string_view child_socket) {
    Session session(server);
    if (session.run(child_socket)) return true;
    std::fputs("rift: nested Wayland session failed\n", stderr);
    return false;
}
