#include "widget_service.hpp"
#include "config_file.hpp"
#include "launcher_icons.hpp"
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <map>
#include <sys/eventfd.h>
#include <unistd.h>

namespace rift::eidos {
namespace {
// Only explicit local names, no recursive theme crawl or filesystem access while painting.
AppIcon status_image(const std::string& name, const std::vector<files::Root>& roots) {
    for (const auto& root : roots) {
        for (auto size : {"24x24","22x22","16x16","32x32","48x48","64x64"}) {
            for (auto category : {"status","devices","apps"}) {
                auto p = root.data/"icons"/"hicolor"/size/category/(name+".png");
                if (auto img = load_app_icon(p.string(),{root})) return img;
            }
        }
        auto p = root.data/"pixmaps"/(name+".png");
        if (auto img = load_app_icon(p.string(),{root})) return img;
    }
    return {};
}
}
bool WidgetService::start(std::string config, std::string sys, bool trusted) {
    notify_ = eventfd(0,EFD_NONBLOCK|EFD_CLOEXEC);
    if (notify_ < 0) return false;
    try {
        worker_ = std::thread([this,config=std::move(config),sys=std::move(sys),trusted] {
            try { run(config,sys,trusted); }
            catch (const std::exception&) { std::fputs("rift: status worker stopped\n",stderr); }
        });
    } catch (const std::exception&) { return false; }
    return true;
}
void WidgetService::reload() {
    std::lock_guard lock(mutex_);
    ++revision_; ++view_revision_; pending_.reset(); busy_=false; cards_.clear(); ready_=false; feedback_.clear();
    changed_.notify_one();
}
void WidgetService::show(bool v) {
    std::lock_guard lock(mutex_);
    open_=v; ++view_revision_; pending_.reset(); busy_=false; cards_.clear(); ready_=false; feedback_.clear();
    changed_.notify_one();
}
bool WidgetService::activate(const Args& cmd) {
    std::lock_guard lock(mutex_);
    if(!open_ || busy_ || cmd.empty())return false;
    bool valid=false;
    for(const auto& c:cards_)for(const auto* actions:{&c.buttons,&c.outputs})
        for(const auto& a:*actions)if(a.command==cmd)valid=true;
    if(!valid)return false;
    pending_=cmd; busy_=true; changed_.notify_one(); return true;
}
void WidgetService::snapshot(std::vector<Card>& cards,bool& ready,std::string& feedback, QuickStyle* quick) {
    std::lock_guard lock(mutex_); cards=cards_;ready=ready_;feedback=feedback_;
    if(quick) *quick=quick_style_;
}
std::vector<Widget> WidgetService::consume() {
    uint64_t count;
    while (read(notify_,&count,sizeof count)<0 && errno==EINTR) {}
    std::lock_guard lock(mutex_);
    return latest_;
}
WidgetService::~WidgetService() {
    {
        std::lock_guard lock(mutex_);
        stop_ = true;
        changed_.notify_one();
    }
    if (worker_.joinable()) worker_.join();
    if (notify_ >= 0) close(notify_);
}
void WidgetService::run(std::string config, std::string sys, bool trusted) {
    using namespace std::chrono;
#ifdef RIFT_ENABLE_PYTHON_WIDGETS
    struct Cached { steady_clock::time_point due{}; std::optional<std::string> text; };
    std::map<std::string,Cached> cache;
    const files::Root config_root{std::filesystem::path(config).parent_path(),{},geteuid()};
    const auto adapter_dir = config_root.data / "widgets";
#else
    (void)trusted;
#endif
    std::map<std::string,AppIcon> images;
    std::optional<std::vector<files::Root>> roots;
    unsigned seen{};
    std::string source(default_widgets);
    bool native_quick = false;
    while (true) {
        unsigned rev,view;
        bool open;
        std::optional<Args> action;
        std::string feedback;
        {
            std::lock_guard lock(mutex_);
            if (stop_) return;
            rev = revision_; view=view_revision_;open=open_;action.swap(pending_);feedback=feedback_;
        }
        if(action) feedback=query_(*action)?"":"Action unavailable";
        auto sample = read_status(sys);
        std::vector<CardSpec> card_specs;
        QuickStyle quick_style;
        std::vector<WidgetSpec> specs;
        std::string error;
        bool decoded = false;
        if (rev != seen) {
            std::error_code ec;
            auto status = std::filesystem::symlink_status(config,ec);
            auto candidate = (status.type() == std::filesystem::file_type::not_found &&
                              ec == std::errc::no_such_file_or_directory)
                ? std::optional<std::string>(default_widgets) : read_config(config,error);
            if (candidate && widget_config(*candidate,sample,specs,error,&card_specs,&quick_style)) {
                source = std::move(*candidate);
#ifdef RIFT_ENABLE_PYTHON_WIDGETS
                cache.clear();
#endif
                images.clear(); decoded=true; native_quick=false;
            } else {
                native_quick=true;
                std::fputs("rift: invalid widget configuration; keeping previous strip and using default quick settings\n",stderr);
            }
            seen = rev;
        }
        if (!decoded) decoded=widget_config(source,sample,specs,error,&card_specs,&quick_style);
        if (!decoded || native_quick) {
            // A status-dependent script can become invalid between reloads. Keep the last strip
            // and recover the script on the next valid sample, but fall back to native quick settings now.
            card_specs=default_cards();
            quick_style={};
        }
        {
            std::vector<Widget> next;
#ifdef RIFT_ENABLE_PYTHON_WIDGETS
            std::map<std::string,Cached> keep;
#endif
            std::map<std::string,AppIcon> keep_images;
            for (auto& spec : specs) {
                if (!spec.image_name.empty()) {
                    auto [it, fresh] = images.try_emplace(spec.image_name);
                    if (fresh) {
                        if (!roots) roots = files::data_roots();
                        it->second = status_image(it->first,*roots);
                    }
                    keep_images.emplace(*it);
                    spec.item.image = it->second;
                    if (!spec.item.image && spec.item.text.empty() && spec.item.icon.empty()) spec.item.icon = "?";
                }
                if (!spec.python.empty()) {
#ifdef RIFT_ENABLE_PYTHON_WIDGETS
                    auto& c = cache[spec.python];
                    if (trusted && steady_clock::now() >= c.due) {
                        const auto path = adapter_dir/spec.python;
                        auto verified = files::inspect(config_root,"widgets",path,16384);
                        auto script = verified ? read_config(path.string(),error) : std::nullopt;
                        c.text = script ? python_sample(*script) : std::nullopt;
                        c.due = steady_clock::now() + seconds(spec.every);
                    }
                    keep[spec.python] = c;
                    if (c.text) spec.item.text = *c.text;
                    else
#endif
                    {
                        spec.item.state = Signal::Unknown;
                        if (spec.item.text.empty()) spec.item.text = "?";
                    }
                }
                next.push_back(std::move(spec.item));
            }
            std::vector<Card> cards;
            if(open) {
                auto live=[&]{std::lock_guard lock(mutex_);return !stop_ && view==view_revision_;};
                auto query=[&](const Args& a){return live()?query_(a):Reply{};};
                for(const auto& spec:card_specs) {
                    if(!live())break;
                    if(auto c=quick_read(spec.kind,sample,sys,query)) {
                        present_card(*c,spec);
                        const auto& icon=spec.icons[c->state==Signal::On?0:c->state==Signal::Off?1:2];
                        if(c->show_icon && !icon.empty()) {
                            const std::string key="quick/"+icon;
                            auto [it,fresh]=images.try_emplace(key);
                            if(fresh){if(!roots)roots=files::data_roots();it->second=load_app_icon(icon,*roots);}
                            keep_images.emplace(*it);c->image=it->second;
                        }
                        cards.push_back(std::move(*c));
                    }
                }
            }
            if (decoded) {
                images.swap(keep_images);
#ifdef RIFT_ENABLE_PYTHON_WIDGETS
                cache.swap(keep); // Conditional Lua widgets cannot grow the cache without bound.
#endif
            }
            std::lock_guard lock(mutex_);
            const bool fresh = open && view==view_revision_;
            const bool changed = fresh && (!ready_ || cards_!=cards || quick_style_!=quick_style ||
                                            feedback!=feedback_ || action.has_value());
            if (!stop_ && rev == revision_) quick_style_=std::move(quick_style);
            if (fresh) {
                cards_=std::move(cards); ready_=true; feedback_=std::move(feedback);
                if (action) busy_=false;
            }
            if (!stop_ && rev == revision_ && (changed || (decoded && next != latest_))) {
                if (decoded) latest_ = std::move(next);
                const uint64_t one = 1;
                while (write(notify_,&one,sizeof one)<0 && errno==EINTR) {}
            }
        }
        std::unique_lock lock(mutex_);
        changed_.wait_for(lock,seconds(5),[&]{ return stop_ || revision_ != seen || view!=view_revision_ || pending_.has_value(); });
    }
}
}
