#pragma once

// Private state shared by Rift's nested compositor implementation units.
#include "pointer.hpp"
#include "native_keyboard.hpp"
#include "native_backend.h"
#include "hook.hpp"
#include "layout.hpp"
#include "theme.hpp"
#include "widget_service.hpp"
#include "desktop_bus.hpp"
#include "eidos_tray.hpp"
#include "eidos_notices.hpp"
#include "notice_render.hpp"
#include "quick_view.hpp"
#include "config_file.hpp"
#include "runtime_config.hpp"
#include "launcher.hpp"
#include "seat_clipboard.hpp"
#include "bindings.hpp"
#include "output.h"
#include "effect.h"
#include "ghost.h"
#include "floating.hpp"
#include <memory>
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
#include <unistd.h>
#include <xkbcommon/xkbcommon-keysyms.h>
#include <cstdio>
#include <list>
#include <string>
#include <type_traits>
#include <sys/stat.h>

namespace rift::nested {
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
    rift::Rect traced_geometry{};
    Hook gone, commit, map, unmap, set_title, set_app_id, maximize, fullscreen;

    Window(Session& session, rift::WindowId id, std::size_t workspace, wlr_xdg_toplevel* top)
        : session(session), id(id), workspace(workspace), top(top), spec{id} {}
    void on_title(void*);
    void on_app_id(void*);
    void request_mode(bool fullscreen);
    void on_maximize(void*) { request_mode(false); }
    bool ordinary_tile() const;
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
    rift::RuntimeConfig settings;
    wlr_seat* seat{};
    // The host's keyboard on the same seat as Pointer, and its child-seat adapter.
    wl_keyboard* host_keyboard{};
    std::unique_ptr<wlr_keyboard> host_device;
    wlr_keyboard* kb{}; // installed only after receiving a valid XKB map
    bool host_focused{}, host_entering{}, host_keymap_valid{};
    std::optional<xkb_layout_index_t> host_group; // received, not a local default
    std::set<uint32_t> inherited_keys;
    rift::Pointer pointer;
    rift::NativeKeyboard native_keys;
    Hook device_added, seat_activation, input_gone;
    void on_native_device(void*);
    void on_native_activation(void*);
    void on_input_gone(void*);
    void use_native_keyboard(wlr_keyboard*);
    void sync_native_focus();
    std::list<Window> windows; // Stable object addresses and opening order across unmap/remap.
    // A one-use handoff between independent toplevels on one live connection.
    // Allocate only for an explicitly adjusted window. No process IDs or titles.
    struct PlacementHint {
        Session& session;
        wl_client* client;
        std::string app;
        rift::WindowId owner; // 0 while the original is gone
        bool floating{};
        std::optional<rift::Rect> box;
        Hook disconnected;
        PlacementHint(Session&, wl_client*, const std::string&, rift::WindowId);
        void forget(void*);
    };
    std::list<PlacementHint> placement_hints;
    void track_placement(Window&);
    void restore_placement(Window&);
    void finish_placement(Window&);
    bool single_root(const Window&) const;
    std::list<Popup> popups;
    std::list<Decoration> decorations;
    rift::WindowId next_id = 1;
    // Counts bounded diagnostic events, not frames. Zero is also the normal off state.
    unsigned window_trace_left{};
    void trace_window(const Window& win, const char* event);
    rift::Workspaces<Window> desks;
    using Modes = rift::WindowModes;
    Window*& active() { return desks.here().active; }
    Modes& mode() { return desks.here().mode; }
    bool here(const Window& win) const { return win.workspace == desks.current(); }
    std::array<rift::SplitRatios,rift::workspace_count> split_ratios;
    std::vector<rift::Split> seams;
    const rift::Split* seam_at(double x,double y);
    std::pair<Window*, unsigned> float_edge_at(double x,double y);
    const char* resize_cursor(double x,double y);
    uint32_t drag_modifiers() const;
    void finish_drag(bool commit,double x,double y);
    void cancel_drag();
    Window* tile_hit(double x,double y);
    bool can_swap_tiles(Window& from,Window& to);
    void refresh_tile_drop();
    struct Drag { Window* win; rift::Rect box; double x,y; unsigned edges; std::optional<rift::Split> seam{};
        int dx{},dy{};
        double drop_x{},drop_y{};
        Window* hovered{};
        Window* target{};
    };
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
    void remove_ghosts(std::optional<rift::WindowId> id = {});
    void close_image(Window& win);
    bool animate_ghosts(Window::Clock::time_point now);
    rift::eidos::DeskState painted_desks;
    std::string keyboard_layout, painted_keyboard_layout, painted_title;
    rift::eidos::PanelTargets panel_targets;
    rift::eidos::WidgetService widget_service;
    std::vector<rift::eidos::Widget> widgets, painted_widgets;
    wl_event_source* widget_events{};
    eidos::DesktopBus desktop_bus;
    eidos::Tray tray;
    eidos::Notices notices;
    std::vector<eidos::Widget> status_widgets;
    void refresh_status();
    struct ToastPeriod { Window::Clock::time_point start; eidos::ToastAnimation spec; bool exit; };
    std::map<uint32_t,ToastPeriod> toast_periods;
    std::vector<eidos::Notice> toast_models;
    std::vector<eidos::NoticeHit> toast_hits;
    std::vector<Rect> toast_cards;
    std::vector<int> toast_radii;
    std::vector<uint32_t> toast_ids;
    bool toast_animating=false;
    int toast_w{},toast_h{},toast_panel{};
    void sync_notices();
    bool tick_notices(Window::Clock::time_point now);
    std::vector<std::pair<Rect,int32_t>> tray_menu_hits;
    int tray_menu_x{};
    Rect tray_menu_box{};
    std::optional<int32_t> tray_menu_hover;
    bool notice_hover(double,double);
    void paint_tray_menu();
    bool toast_dirty=true;
    void paint_notices();
    bool notice_press(double,double,uint32_t);
    bool quick{},outputs{},card_ready{};
    int quick_page{}, selected_hit=-1;
    std::string feedback;
    std::vector<rift::eidos::Card> cards;
    std::vector<rift::eidos::Hit> hits;
    rift::Rect quick_box{};
    rift::eidos::QuickStyle quick_style;
    bool paint_quick();
    void close_quick();
    void open_quick();
    void quick_action(rift::eidos::Hit hit);
    rift::Rect workarea();
    bool toggle_floating();
    bool start_drag(double x,double y,uint32_t button);
    void drag_motion(double x,double y);
    bool shell_press(double x,double y,uint32_t b);
    void quick_key(xkb_keysym_t sym);
    static int widgets_ready(int, uint32_t, void* data);
    // Update the pixels and their exclusive area in the same event-loop turn.
    bool update_panel(const rift::eidos::Style& candidate);
    Hook key, mods;
    Hook new_top, new_popup, new_decoration, request_selection;
    void set_selection(void* data);
    Hook frame, resize, output_gone, backend_gone, native_output_added, pending_output_gone;
    wlr_output* pending_output{};
    void bind_output_hooks();
    void on_native_output(void*);
    void on_pending_output_gone(void*);
    bool try_native_rebind();
    void resume_native_output();
    wl_event_source* present_timer{};
    bool await_seat{}, present_retry{};
    static int recover_present(void*);
    std::string socket_name;
    wl_event_source* child_signal{};
    std::vector<pid_t> children;
    rift::Bindings bindings;
    rift::eidos::Launcher launcher;
    wl_event_source* launcher_events{};
    static int launcher_ready(int, uint32_t, void*);
    bool launch_failed = false;
    uint32_t binding_mod = WLR_MODIFIER_LOGO;
    std::set<uint32_t> consumed;
    // Delay the binding modifier until we know whether this is a WM shortcut.
    // Ordinary modified keys and standalone modifier taps still reach clients.
    std::map<uint32_t, uint32_t> pending_mod;
    bool modifier_used{}, pass_modifier{};
    bool ok = true, shutting_down = false;

    void load_bindings(bool startup);
    bool paint_launcher();
    std::optional<Window::Clock::time_point> launcher_opened;
    bool animate_launcher(Window::Clock::time_point now);
    void open_launcher();
    void close_launcher();
    void launcher_key(xkb_keysym_t sym, uint32_t code);
    void reload_theme(bool startup = false);
    void cancel_theme_reload();
    using WallpaperTexture = std::unique_ptr<wlr_texture, decltype(&rift_wallpaper_destroy)>;
    struct WallpaperIdentity {
        std::string path;
        struct stat file{};
        uint32_t color{};
        rift::eidos::WallpaperQuality quality{};
    };
    struct StagedWallpaper {
        bool reuse{};
        std::optional<WallpaperIdentity> identity;
        WallpaperTexture texture{nullptr, rift_wallpaper_destroy};
    };
    std::optional<WallpaperIdentity> wallpaper_identity;
    void apply_theme(const rift::eidos::Style&, StagedWallpaper, const char* source, const uint32_t* pixels);
#ifdef RIFT_HAS_EFFECTS
    using EffectJob = std::unique_ptr<rift_effect_job, decltype(&rift_effect_job_destroy)>;
    struct PendingTheme {
        rift::eidos::Style style;
        std::string source;
        StagedWallpaper wallpaper;
        EffectJob job{nullptr, rift_effect_job_destroy};
    };
    std::optional<PendingTheme> pending_theme;
    EffectJob retiring_shader{nullptr, rift_effect_job_destroy};
    wl_event_source* theme_timer{};
    void supersede_pending_theme();
    bool arm_theme_timer();
    static int poll_theme(void*);
#endif
    void spawn_command(const rift::Argv& command);
    static int reap(int, void* data);
    Window* neighbor(Window* from, bool forward);
    void select(Window* win);
    Window* owner(wlr_surface* hit);
    void select_surface(wlr_surface* hit);

    void workspace_key(rift::WorkspaceCommand command);
    void perform(Action cmd);
    std::optional<rift::Bindings::Target> binding(uint32_t code, xkb_keysym_t sym) const;
    wlr_keyboard_modifiers visible_mods() const;
    void publish_modifier();

    void publish_for_mouse();
    void fail(const char* message);
    void focus();
    KeyRepeat key_repeat;
    wl_event_source* key_repeat_timer{};
    wlr_keyboard* key_repeat_owner{}; // compared, never dereferenced
    void apply_key_repeat(wlr_keyboard*);
    void cancel_key_repeat();
    bool modal_repeats(xkb_keysym_t sym, uint32_t code) const;
    void arm_key_repeat(uint32_t code);
    static int repeat_key(void*);
    void on_key(void* p);
    void on_modifiers(void*);
    void set_host_keyboard(wl_seat*);
    void lose_host_keyboard_focus();
    void refresh_host_layout();
    // A first configure can offer a tile, but cannot take space/focus from a
    // real client until the newcomer commits content and maps.
    std::vector<rift::Placement> placements(Window* preview, Modes view);
    void arrange(bool animate_layout = false);
    void on_decoration(void* p);
    void on_top(void* p);
    void on_popup(void* p);
    void on_frame(void*);
    void on_resize(void* p);
    void on_output_gone(void*);
    void on_backend_gone(void*);
    bool run(bool native, std::string_view socket);
    ~Session();

};
}
