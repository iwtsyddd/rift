#include "nested_session.hpp"
#include "scroll_stats.h"
#include <linux/input-event-codes.h>
extern "C" {
#include <wlr/util/edges.h>
}

namespace rift::nested {

void Session::remove_ghosts(std::optional<rift::WindowId> id) {
    std::erase_if(closing,[&](const Closing& g) {
        if (id && g.id!=*id) return false;
        rift_ghost_end(g.image);
        return true;
    });
}

void Session::close_image(Window& win) {
    const auto& t=style.animations.close;
    if (!graphics.output || mode().exclusive() || !win.tile || !t || !t->ms) return;
    auto* image=rift_ghost_begin(&win.scene);
    if (!image) return;
    if (closing.size()>=4) remove_ghosts(closing.front().id);
    closing.push_back({win.id,image,{Window::Clock::now(),*t}});
    rift_schedule_frame(&graphics);
}

bool Session::animate_ghosts(Window::Clock::time_point now) {
    std::erase_if(closing,[now](const Closing& g) {
        const auto time=g.motion.time(now);
        if (time>=1) { rift_ghost_end(g.image); return true; }
        const auto p=rift::motion::sample(g.motion.track,time);
        rift_ghost_pose(g.image,p.scale,p.x,p.y,p.opacity);
        return false;
    });
    return !closing.empty();
}

rift::Rect Session::workarea() {
    int w{},h{}; rift_output_size(&graphics,&w,&h);
    return rift::work_area({w,h},reserve);
}

bool Session::toggle_floating() {
    Window* win=active();
    if (!win || !win->mapped || !here(*win) || !focus_available() || mode().exclusive()) return false;
    const auto area=workarea();
    if (!area.width || !area.height) return false;
    if (!win->floating && !win->saved_float)
        win->saved_float=win->centered_float(area,win->tile ? win->tile->width : 0,
                                            win->tile ? win->tile->height : 0);
    win->floating=!win->floating;
    track_placement(*win);
    win->opening.reset(); win->retiling.reset(); win->focusing.reset();
    rift_window_stack(&win->scene,win->floating);
    arrange(); pointer.refresh();
    return true;
}

const rift::Split* Session::seam_at(double x,double y) {
    if (!focus_available() || mode().exclusive()) return nullptr;
    for (auto it=seams.rbegin();it!=seams.rend();++it) {
        const auto& a=it->area;
        if (x<a.x || y<a.y || x>=a.x+a.width || y>=a.y+a.height || it->low>=it->high) continue;
        // Only hit-test after identifying a candidate; the topmost app or
        // popup owns its pixels, and most motion isn't anywhere near a seam.
        if (std::abs((it->across?x-a.x:y-a.y)-it->cut)<=5)
            return rift_surface_at(&graphics,x,y) ? nullptr : &*it;
    }
    return nullptr;
}

uint32_t Session::drag_modifiers() const {
    return kb ? wlr_keyboard_get_modifiers(kb) & ~(WLR_MODIFIER_CAPS|WLR_MODIFIER_MOD2) : 0;
}

std::pair<Window*, unsigned> Session::float_edge_at(double x,double y) {
    if (!focus_available() || mode().exclusive()) return {};
    const auto area=workarea();
    if (x<area.x || x>=area.x+area.width || y<area.y || y>=area.y+area.height) return {};
    unsigned edges{};
    const auto* scene=rift_float_edge_at(&graphics,x,y,&edges);
    if (!scene) return {};
    auto* win=owner(scene->main_surface);
    if (!win || !win->mapped || !here(*win) || !win->floating || !win->tile) return {};
    const auto& limits=win->top->current;
    if (limits.max_width>0 && limits.max_width<=limits.min_width)
        edges&=~(WLR_EDGE_LEFT|WLR_EDGE_RIGHT);
    if (limits.max_height>0 && limits.max_height<=limits.min_height)
        edges&=~(WLR_EDGE_TOP|WLR_EDGE_BOTTOM);
    return edges ? std::pair{win,edges} : std::pair<Window*,unsigned>{};
}

const char* Session::resize_cursor(double x,double y) {
    if (drag_modifiers()) return nullptr;
    switch (float_edge_at(x,y).second) {
    case WLR_EDGE_TOP|WLR_EDGE_LEFT: return "nw-resize";
    case WLR_EDGE_TOP|WLR_EDGE_RIGHT: return "ne-resize";
    case WLR_EDGE_BOTTOM|WLR_EDGE_LEFT: return "sw-resize";
    case WLR_EDGE_BOTTOM|WLR_EDGE_RIGHT: return "se-resize";
    case WLR_EDGE_TOP: case WLR_EDGE_BOTTOM: return "ns-resize";
    case WLR_EDGE_LEFT: case WLR_EDGE_RIGHT: return "ew-resize";
    default: break;
    }
    const auto* seam=seam_at(x,y);
    return seam ? (seam->across ? "ew-resize" : "ns-resize") : nullptr;
}

void Session::cancel_drag() {
    if (!drag) return;
    auto* moving=graphics.drag_source ? drag->win : nullptr;
    auto* resizing=drag->edges ? drag->win : nullptr;
    drag.reset();
    if (resizing && !shutting_down) {
        wlr_xdg_toplevel_set_resizing(resizing->top,false);
        resizing->place();
    }
    rift_drop_outline(&graphics,0,0,0,0,0);
    rift_drag_source(&graphics,nullptr);
    if (moving) moving->place();
}

Window* Session::tile_hit(double x,double y) {
    auto* target=owner(rift_surface_at(&graphics,x,y));
    if (!target || target->floating || !target->tile || !target->mapped || !here(*target)) return nullptr;
    const auto& r=target->displayed;
    // A popup protruding beyond its owning tile is not itself a drop target.
    if (x<r.x || y<r.y || x>=r.x+r.width || y>=r.y+r.height) return nullptr;
    return target;
}

// Ratios belong to the cuts in the tree. Swapping the clients attached to
// two leaf positions shouldn't reset those cuts.
static void swap_cut_keys(rift::SplitRatios& ratios,rift::WindowId a,rift::WindowId b) {
    auto ra=ratios.extract(a); auto rb=ratios.extract(b);
    if (!ra.empty()) { ra.key()=b; ratios.insert(std::move(ra)); }
    if (!rb.empty()) { rb.key()=a; ratios.insert(std::move(rb)); }
}

bool Session::can_swap_tiles(Window& from,Window& to) {
    std::vector<rift::WindowSpec> proposed;
    for (const auto& win:windows) if (win.mapped && here(win) && !win.floating) {
        proposed.push_back(&win==&from ? to.spec : &win==&to ? from.spec : win.spec);
    }
    auto ratios=split_ratios[desks.current()];
    swap_cut_keys(ratios,from.id,to.id);
    int w{},h{}; rift_output_size(&graphics,&w,&h);
    auto candidate=rift::tile_layout({w,h},reserve,proposed,from.id,ratios);
    return std::all_of(candidate.begin(),candidate.end(),[](auto& p){return p.rect.has_value();});
}

void Session::refresh_tile_drop() {
    if (!drag || !graphics.drag_source) return;
    auto& d=*drag;
    auto* hovered=tile_hit(d.drop_x,d.drop_y);
    if (d.hovered!=hovered) {
        d.hovered=hovered;
        d.target=hovered && hovered!=d.win && can_swap_tiles(*d.win,*hovered) ? hovered : nullptr;
    }
    if (d.target) {
        auto r=d.target->displayed;
        auto color=style.border_active;
        if ((color>>24)+((color>>16)&255)+((color>>8)&255)<192) color=0xf5f8ffff;
        rift_drop_outline(&graphics,r.x,r.y,r.width,r.height,color);
    } else rift_drop_outline(&graphics,0,0,0,0,0);
}

void Session::finish_drag(bool commit,double x,double y) {
    if (!drag) return;
    auto* from=graphics.drag_source ? drag->win : nullptr;
    auto* to=commit && from && !mode().exclusive() ? tile_hit(x,y) : nullptr;
    if (to==from || (to && !can_swap_tiles(*from,*to))) to=nullptr;
    auto pose=from ? from->layout_box : rift::Rect{};
    pose.x+=drag->dx; pose.y+=drag->dy;
    cancel_drag();
    if (!to) return;
    from->layout_box=pose;
    // Swap stable list nodes (Wayland listeners hold Window addresses).
    auto a=std::find_if(windows.begin(),windows.end(),[&](Window& w){return &w==from;});
    auto b=std::find_if(windows.begin(),windows.end(),[&](Window& w){return &w==to;});
    auto swap=[&] {
        auto after=std::next(a);
        if (after==b) windows.splice(a,windows,b);
        else if (std::next(b)==a) windows.splice(b,windows,a);
        else { windows.splice(a,windows,b); windows.splice(after,windows,a); }
    };
    swap();
    swap_cut_keys(split_ratios[desks.current()],from->id,to->id);
    arrange(true);
}

bool Session::start_drag(double x,double y,uint32_t button) {
    if (!focus_available() || mode().exclusive()) return false;
    if (button!=BTN_LEFT) return false;
    const auto mods=drag_modifiers();
    if (!mods) {
        auto [win,edges]=float_edge_at(x,y);
        if (win) {
            select(win);
            track_placement(*win);
            drag=Drag{win,*win->tile,x,y,edges};
            wlr_xdg_toplevel_set_resizing(win->top,true);
            return true;
        }
        if (const auto* edge=seam_at(x,y)) { drag=Drag{nullptr,{},x,y,0,*edge}; return true; }
        return false;
    }
    if (!kb || mods!=binding_mod) return false;
    auto* win=owner(rift_surface_at(&graphics,x,y));
    if (!win || !here(*win) || !win->mapped || !win->tile) return false;
    select(win);
    modifier_used=true;
    if (win->floating) track_placement(*win);
    drag=Drag{win,*win->tile,x,y,0};
    if (!win->floating) {
        win->opening.reset(); win->retiling.reset(); win->focusing.reset();
        win->animate(Window::Clock::now());
        rift_drag_source(&graphics,&win->scene);
        drag->drop_x=x; drag->drop_y=y;
        refresh_tile_drop();
    }
    return true;
}

void Session::drag_motion(double x,double y) {
    if (!drag) return;
    auto& d=*drag;
    if (d.seam) {
        const auto& edge=*d.seam;
        const double change=edge.across ? x-d.x : y-d.y;
        const int cut=std::lround(std::clamp(edge.cut+change,double(edge.low),double(edge.high)));
        const int extent=edge.across ? edge.area.width : edge.area.height;
        auto& ratio=split_ratios[desks.current()][edge.key];
        const double fraction=double(cut)/extent;
        if (ratio.fraction!=fraction || ratio.across!=edge.across) {
            ratio={edge.across,fraction}; arrange(false);
        }
        return;
    }
    if (graphics.drag_source) {
        d.drop_x=x; d.drop_y=y;
        const int dx=std::lround(x-d.x),dy=std::lround(y-d.y);
        if (d.dx!=dx || d.dy!=dy) { d.dx=dx; d.dy=dy; d.win->place(); }
        refresh_tile_drop();
        return;
    }
    auto r=d.box;
    const int dx=std::lround(x-d.x),dy=std::lround(y-d.y);
    const auto area=workarea();
    if (d.edges) {
        const auto& limits=d.win->top->current;
        r=rift::resize_float(r,area,{limits.min_width,limits.min_height},{limits.max_width,limits.max_height},
            dx,dy,d.edges&WLR_EDGE_LEFT ? -1 : d.edges&WLR_EDGE_RIGHT ? 1 : 0,
            d.edges&WLR_EDGE_TOP ? -1 : d.edges&WLR_EDGE_BOTTOM ? 1 : 0);
    } else {
        r.x+=dx; r.y+=dy;
        r=d.win->fit(r,area);
    }
    if (r.width && r.height && r!=d.win->tile) {
        // Other windows and the panel don't depend on a float's dimensions.
        d.win->saved_float=r;
        d.win->retile(r,Window::Clock::now(),false);
        if (d.win->top->scheduled.width!=r.width || d.win->top->scheduled.height!=r.height)
            wlr_xdg_toplevel_set_size(d.win->top,r.width,r.height);
    }
}

Window* Session::neighbor(Window* from, bool forward) {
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

void Session::select(Window* win) {
    if (!win || !here(*win) || !win->mapped || active() == win) return;
    if (mode().exclusive() && !focus_available()) return;
    mode() = {}; // Explicitly selecting a different window leaves both modes.
    active() = win;
    if (win->floating) rift_window_stack(&win->scene,true);
    arrange(); // Only alters geometry when the minimum-size fallback requires it.
    focus();
}

Window* Session::owner(wlr_surface* hit) {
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

void Session::select_surface(wlr_surface* hit) { select(owner(hit)); }

void Session::workspace_key(rift::WorkspaceCommand command) {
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

std::vector<rift::Placement> Session::placements(Window* preview, Modes view) {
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
    if (!preview) seams.clear();
    if (exclusive) return result;
    auto tiles=rift::tile_layout({width,height},reserve,tiled,selected ? std::optional{selected->id} : std::nullopt,
        split_ratios[preview?preview->workspace:desks.current()],preview?nullptr:&seams);
    auto it=tiles.begin();
    for (auto& p : result) if (it!=tiles.end() && it->id==p.id) p.rect=(it++)->rect;
    return result;
}

void Session::trace_window(const Window& win, const char* event) {
    if (!window_trace_left) return;
    pid_t pid{};
    wl_client_get_credentials(wl_resource_get_client(win.top->resource), &pid, nullptr, nullptr);
    const auto& g = win.top->base->geometry;
    const auto& requested = win.top->requested;
    const auto& configured = win.top->scheduled;
    const auto& ws = desks.at(win.workspace);
    const auto tile = win.tile.value_or(rift::Rect{});
    const auto area = workarea();
    const auto peers = std::count_if(windows.begin(), windows.end(), [&win](const auto& other) {
        return other.mapped && other.workspace == win.workspace;
    });
    // Report sizes, flags and IDs only: clients control title/app_id and may put
    // file names or other data in them. Don't print any client-supplied strings.
    std::fprintf(stderr,
        "rift-window %s id=%llu pid=%d ws=%zu current=%zu members=%zu "
        "mapped=%d float=%d parent=%d focus_available=%d active=%d "
        "request=%d/%d mode=%d/%d startup_max=%d configured=%dx%d/%d/%d/%d "
        "min=%dx%d geometry=%dx%d target=%d,%d,%dx%d area=%dx%d\n",
        event, static_cast<unsigned long long>(win.id), static_cast<int>(pid), win.workspace + 1,
        desks.current() + 1, static_cast<std::size_t>(peers),
        win.mapped, win.floating, win.top->parent != nullptr, focus_available(), active() == &win,
        requested.maximized, requested.fullscreen, ws.mode.maximized, ws.mode.fullscreen, ws.mode.startup_maximize,
        configured.width, configured.height, configured.maximized, configured.fullscreen, configured.activated,
        win.spec.min_width, win.spec.min_height, g.width, g.height,
        tile.x, tile.y, tile.width, tile.height, area.width, area.height);
    if (!--window_trace_left) std::fputs("rift-window limit reached\n", stderr);
}

// Every ordinary tile is constrained by Rift's grid, on every edge (even
// where the grid ends at the output). Never synthesize maximize for legacy
// clients that cannot receive tiled state; exclusive modes are independent.
static void configure_tiled(wlr_xdg_toplevel* top, bool tiled) {
    if (wl_resource_get_version(top->resource) < 2) return;
    const uint32_t edges = tiled ? WLR_EDGE_TOP|WLR_EDGE_BOTTOM|WLR_EDGE_LEFT|WLR_EDGE_RIGHT : 0;
    if (top->scheduled.tiled != edges) wlr_xdg_toplevel_set_tiled(top,edges);
}

void Session::arrange(bool animate_layout) {
    if (!graphics.output) return; // Last tile geometry stays valid until rebind.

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
        const bool activated = active() == &win;
        configure_tiled(win.top, !win.floating && !full && !max);
        const bool trace = window_trace_left && (next != win.tile ||
            win.top->scheduled.maximized != max || win.top->scheduled.fullscreen != full ||
            win.top->scheduled.activated != activated);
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
        if (trace) trace_window(win, "layout");
    }
}

void Session::on_decoration(void* p) { decorations.emplace_back(*this, static_cast<wlr_xdg_toplevel_decoration_v1*>(p)); }

void Session::on_top(void* p) {
    auto* top = static_cast<wlr_xdg_toplevel*>(p);
    auto* parent = top->parent ? owner(top->parent->base->surface) : nullptr;
    auto& win = windows.emplace_back(*this, next_id++, parent ? parent->workspace : desks.current(), top);
    win.attach();
}

void Session::on_popup(void* p) {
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

void Decoration::destroy(void*) {
    session.decorations.remove_if([this](Decoration& other) { return &other == this; });
}

static wl_client* connection(const Window& win) {
    return wl_resource_get_client(win.top->resource);
}

Session::PlacementHint::PlacementHint(Session& s, wl_client* c, const std::string& app_id, rift::WindowId id)
    : session(s), client(c), app(app_id), owner(id) {
    disconnected.on_disconnect<&PlacementHint::forget>(client,this);
}
void Session::PlacementHint::forget(void*) {
    session.placement_hints.remove_if([this](auto& h) { return &h==this; });
}
bool Session::single_root(const Window& win) const {
    // Count hidden peers too. A not-yet-identified root is ambiguous.
    return !win.top->parent && !win.app_id.empty() && win.app_id.size()<=255 &&
        std::ranges::none_of(windows,[&](const Window& other) {
            return &other!=&win && !other.top->parent && connection(other)==connection(win) &&
                (other.app_id.empty() || other.app_id==win.app_id);
        });
}
void Session::track_placement(Window& win) {
    if (!single_root(win)) return;
    auto* c=connection(win);
    const auto it=std::ranges::find_if(placement_hints,[&](const auto& h) {
        return h.client==c && h.app==win.app_id;
    });
    if (it!=placement_hints.end()) {
        it->owner=win.id;
        placement_hints.splice(placement_hints.end(),placement_hints,it);
        return;
    }
    if (placement_hints.size()>=32) placement_hints.pop_front();
    placement_hints.emplace_back(*this,c,win.app_id,win.id);
}
void Session::restore_placement(Window& win) {
    if (!win.first_map || win.top->parent) return;
    auto it=std::ranges::find_if(placement_hints,[&](const auto& h) {
        return h.client==connection(win) && h.app==win.app_id;
    });
    if (it==placement_hints.end()) return;
    if (!single_root(win) || (it->owner && it->owner!=win.id)) {
        placement_hints.erase(it);
        return;
    }
    if (!it->owner) {
        win.floating=it->floating;
        win.saved_float=it->box;
        win.first_map=false; // use this preference in the *first* configure
        it->owner=win.id;
    }
}
void Session::finish_placement(Window& win) {
    auto it=std::ranges::find(placement_hints,win.id,&PlacementHint::owner);
    if (it==placement_hints.end()) return;
    if (!single_root(win) || win.app_id!=it->app) { placement_hints.erase(it); return; }
    it->owner=0;
    it->floating=win.floating;
    it->box=win.saved_float;
}
void Window::on_app_id(void*) {
    app_id=top->app_id ? top->app_id : "";
    // Changing identity or opening a second same-app root invalidates the
    // cross-role handoff, never the state of either existing window.
    auto* client=connection(*this);
    session.placement_hints.remove_if([&](auto& h) {
        return h.client==client && ((h.owner==id && h.app!=app_id) ||
            (!top->parent && h.owner && h.owner!=id && h.app==app_id));
    });
}
void Window::on_title(void*) {
    title = rift::eidos::panel_title(top->title ? std::string_view(top->title,strnlen(top->title,512))
                                              : std::string_view{});
    if (mapped && session.active()==this && session.style.panel.focus_header)
        session.update_panel(session.style);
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
        const auto& drag=session.drag;
        const unsigned edges=drag && drag->win==this ? drag->edges : 0;
        const int x=target.x+(edges&WLR_EDGE_LEFT ? target.width-w : 0);
        const int y=target.y+(edges&WLR_EDGE_TOP ? target.height-h : 0);
        rift_window_place(&scene,top->base,true,x,y,w,h,x,y,w,h,1);
        return;
    }
    // Render only committed geometry. If the last buffer is smaller than
    // the moving clip, the uncovered part stays empty and can't receive
    // clicks; a newly committed oversized buffer is simply cropped.
    const int w = std::min(layout_box.width, geo.width);
    const int h = std::min(layout_box.height, geo.height);
    const auto& r = displayed;
    const bool lifted=session.graphics.drag_source==&scene && session.drag.has_value();
    const int dx=lifted ? session.drag->dx : 0, dy=lifted ? session.drag->dy : 0;
    rift_window_place(&scene, top->base, tile.has_value(), target.x+dx, target.y+dy, w, h,
                      r.x+dx, r.y+dy, r.width, r.height, content_scale);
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
bool Window::ordinary_tile() const {
    return !top->parent && !(first_map ? session.bindings.starts_floating(app_id) : floating);
}
void Window::configure_preview() {
    const bool tiled = ordinary_tile();
    const auto& current = session.mode();
    const bool allowed = session.here(*this) && session.focus_available() &&
        (!current.exclusive() || (current.startup_maximize && tiled));
    const bool full = allowed && top->requested.fullscreen;
    // A toolkit commonly restores maximized before its first commit. A tiled
    // file manager must not cover an existing terminal just because it was
    // last closed maximized. Fullscreen and managed floating clients are distinct.
    const bool max = allowed && top->requested.maximized && !full && (!tiled || !session.active());
    wlr_xdg_toplevel_set_maximized(top, max);
    wlr_xdg_toplevel_set_fullscreen(top, full);
    configure_tiled(top, !(first_map ? session.bindings.starts_floating(app_id) : floating) && !full && !max);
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
            if (!fullscreen || requested) slot.mode.startup_maximize = false;
            (fullscreen ? slot.mode.fullscreen : slot.mode.maximized) = requested;
            session.arrange();
            session.pointer.refresh();
        }
    }
    session.trace_window(*this, fullscreen ? "request-fullscreen" : "request-maximize");
    // Even a duplicate or denied request is acknowledged with the actual state.
    wlr_xdg_surface_schedule_configure(top->base);
}
void Window::on_commit(void*) {
    if (mapped && tile && session.here(*this) && rift_trace_enabled(session.graphics.scroll_stats)) {
        auto* sf=top->base->surface;
        rift_trace(session.graphics.scroll_stats,RIFT_T_CONTENT,0,
            pixman_region32_not_empty(&sf->buffer_damage),!wl_list_empty(&sf->current.frame_callback_list),0);
    }
    const bool min_changed = spec.min_width != top->current.min_width ||
                             spec.min_height != top->current.min_height;
    spec = {id, top->current.min_width, top->current.min_height};
    const bool max_changed=max_size.width!=top->current.max_width || max_size.height!=top->current.max_height;
    max_size={top->current.max_width,top->current.max_height};
    if (top->base->initial_commit) {
        session.restore_placement(*this);
        // Version 5 requires this before the first xdg_surface.configure.
        // Rift supports maximize/fullscreen, not client-requested minimize
        // or a compositor window menu.
        if (wl_resource_get_version(top->resource) >= 5)
            wlr_xdg_toplevel_set_wm_capabilities(top, WLR_XDG_TOPLEVEL_WM_CAPABILITIES_MAXIMIZE |
                                                      WLR_XDG_TOPLEVEL_WM_CAPABILITIES_FULLSCREEN);
        configure_preview();
        session.trace_window(*this, "initial");
        // Also send an initial configure for an empty work area.
        wlr_xdg_surface_schedule_configure(top->base);
    } else if (mapped) {
        if (min_changed || (floating && max_changed)) {
            if (session.here(*this)) session.cancel_drag();
            session.arrange();
        }
        // Window geometry may change on commit even when tile size did not.
        // ACK alone does not reach this path or replace the displayed buffer.
        place();
        if (session.window_trace_left) {
            const auto& g=top->base->geometry;
            const rift::Rect current{g.x,g.y,g.width,g.height};
            if (current != traced_geometry || min_changed || max_changed)
                session.trace_window(*this, "commit");
            traced_geometry=current;
        }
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
    const bool tiled = ordinary_tile();
    if (session.here(*this) && session.mode().startup_maximize && tiled && session.focus_available())
        session.mode() = {};
    if (!session.here(*this)) {
        auto& slot = session.desks.at(workspace);
        if (!slot.active) slot.active = this; // Map/remap on the original workspace without stealing focus.
        opening.reset();
    } else if (!session.mode().exclusive() && (!session.active() || session.focus_available())) {
        // Another client can map between our initial configure and this buffer.
        const bool can_restore_max = !tiled || !session.active();
        session.active() = this;
        if (session.focus_available()) {
            session.mode().fullscreen = top->scheduled.fullscreen;
            session.mode().maximized = (can_restore_max && top->scheduled.maximized) ||
                                     (session.mode().fullscreen && top->requested.maximized);
            session.mode().startup_maximize = tiled && session.mode().maximized && !session.mode().fullscreen;
        }
    }
    if (session.here(*this)) session.cancel_drag();
    session.arrange(true);
    session.focus();
    session.trace_window(*this, "map");
}
void Window::on_unmap(void*) {
    if (session.here(*this)) session.cancel_drag();
    session.trace_window(*this, "unmap");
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
    session.finish_placement(*this);
    top->base->data = nullptr;
    rift_window_destroy(&scene);
    for (auto& ratios:session.split_ratios) ratios.erase(id);
    auto& ws = session.windows;
    ws.erase(std::find_if(ws.begin(), ws.end(), [this](const Window& w) { return &w == this; }));
}
void Popup::on_destroy(void*) {
    popup->base->data = nullptr;
    auto& ps = session.popups;
    ps.erase(std::find_if(ps.begin(), ps.end(), [this](const Popup& p) { return &p == this; }));
}

} // namespace rift::nested
