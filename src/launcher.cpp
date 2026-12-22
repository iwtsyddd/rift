#include "launcher.hpp"
#include "child_environment.hpp"
#include <gio/gdesktopappinfo.h>
#include <algorithm>
#include <csignal>
#include <filesystem>
#include "launcher_icons.hpp"
#include <array>
#include <map>
#include <set>
#include <unistd.h>
#include <sys/eventfd.h>
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <cerrno>

namespace rift::eidos {
namespace {
constexpr std::size_t max_query = 256, desktop_limit = 128*1024;
std::string fold(const char* text) {
    std::unique_ptr<gchar,decltype(&g_free)> valid{g_utf8_make_valid(text,-1),g_free};
    std::unique_ptr<gchar,decltype(&g_free)> folded{g_utf8_casefold(valid.get(),-1),g_free};
    std::unique_ptr<gchar,decltype(&g_free)> normalized{g_utf8_normalize(folded.get(),-1,G_NORMALIZE_DEFAULT_COMPOSE),g_free};
    return normalized.get();
}
using Desktop=std::shared_ptr<GDesktopAppInfo>;
constexpr auto group=G_KEY_FILE_DESKTOP_GROUP;
Desktop parse(const files::File& file) {
    auto* raw=g_desktop_app_info_new_from_filename(file.path.c_str());
    if (!raw) return {};
    Desktop app(raw,g_object_unref);
    auto* p=app.get();
    if (g_desktop_app_info_get_is_hidden(p) || g_desktop_app_info_get_nodisplay(p) ||
        !g_desktop_app_info_get_show_in(p,"Rift")) return {};
    bool dbus=g_desktop_app_info_get_boolean(p,"DBusActivatable"), term=g_desktop_app_info_get_boolean(p,"Terminal");
    if (!dbus && !term) return app;
    // Keep GIO's desktop Exec field expansion. Never delegate to a host app
    // service or a host terminal server. Both use a regular Exec fallback.
    std::unique_ptr<GKeyFile,decltype(&g_key_file_unref)> key(g_key_file_new(),g_key_file_unref);
    if (!g_key_file_load_from_file(key.get(),file.path.c_str(),G_KEY_FILE_KEEP_TRANSLATIONS,nullptr)) return {};
    std::unique_ptr<char,decltype(&g_free)> exec(g_key_file_get_string(key.get(),group,"Exec",nullptr),g_free);
    if (!exec || !*exec || std::string_view(exec.get()).find("%k")!=std::string_view::npos) return {};
    if (term) {
        const char* terminal=nullptr;
        for (auto bin:{"/usr/bin/foot","/usr/bin/kitty"}) if (!access(bin,X_OK)) {terminal=bin;break;}
        if (!terminal) return {};
        g_key_file_set_string(key.get(),group,"Exec",(std::string(terminal)+" -- "+exec.get()).c_str());
        g_key_file_set_boolean(key.get(),group,"Terminal",false);
    }
    g_key_file_set_boolean(key.get(),group,"DBusActivatable",false);
    raw=g_desktop_app_info_new_from_keyfile(key.get());
    return raw ? Desktop(raw,g_object_unref) : Desktop{};
}
}
struct Launcher::Catalog {
    struct Entry {
        Desktop app;
        files::Root root;
        std::filesystem::path source;
        files::File stamp;
        std::string title, normalized, extra, id;
    };
    std::vector<files::Root> roots=files::data_roots();
    std::vector<Entry> entries;
    std::map<std::size_t,AppIcon> icons;
};
std::unique_ptr<Launcher::Catalog> Launcher::scan(const std::function<bool()>& cancelled) {
    namespace fs=std::filesystem;
    auto catalog=std::make_unique<Catalog>();
    std::set<std::string> seen;
    std::size_t visited=0;
    for (auto& root:catalog->roots) {
        if (cancelled()) return {};
        const auto dir=root.data/"applications";
        std::error_code ec;
        for (fs::recursive_directory_iterator it(dir,fs::directory_options::skip_permission_denied,ec),end;
             it!=end && !ec && visited<32768 && catalog->entries.size()<4096; it.increment(ec)) {
            if (cancelled()) return {};
            ++visited;
            if (it.depth()>=8) it.disable_recursion_pending();
            const auto& file=it->path();
            if (file.extension()!=".desktop") continue;
            auto checked=files::inspect(root,"applications",file,desktop_limit);
            if (!checked) continue;
            auto id=file.lexically_relative(dir).generic_string();
            std::ranges::replace(id,'/','-');
            // Trusted high-priority Hidden/NoDisplay overrides must mask lower IDs.
            if (!seen.insert(id).second) continue;
            auto info=parse(*checked);
            if (!info) continue;
            auto* app=G_APP_INFO(info.get());
            auto* title=g_app_info_get_display_name(app), *exec=g_app_info_get_executable(app);
            if (!title || !*title || !exec || !*exec) continue;
            auto extra=fold(id.c_str());
            const auto add=[&](const char* s){ if (s && *s) { extra+=' '; extra+=fold(s); } };
            add(g_app_info_get_name(app)); add(g_desktop_app_info_get_generic_name(info.get()));
            add(exec);
            if (auto* keywords=g_desktop_app_info_get_keywords(info.get()))
                for (; *keywords; ++keywords) add(*keywords);
            std::unique_ptr<char,decltype(&g_free)> label(g_utf8_make_valid(title,-1),g_free);
            catalog->entries.push_back({std::move(info),root,file,*checked,label.get(),fold(title),std::move(extra),id});
        }
    }
    std::ranges::sort(catalog->entries,[](auto& a,auto& b){ return std::tie(a.normalized,a.id)<std::tie(b.normalized,b.id); });
    return cancelled() ? nullptr : std::move(catalog);
}
struct Launcher::Worker {
    int fd = eventfd(0,EFD_NONBLOCK|EFD_CLOEXEC);
    std::mutex mutex;
    std::condition_variable changed;
    std::atomic<uint64_t> generation{0};
    std::atomic<bool> stop{false};
    uint64_t requested=0, completed=0;
    std::unique_ptr<Catalog> result;
    std::thread thread;

    ~Worker() {
        {
            std::lock_guard lock(mutex);
            stop=true;
        }
        changed.notify_one();
        if (thread.joinable()) thread.join();
        if (fd>=0) close(fd);
    }
    void run() {
        for (;;) {
            uint64_t id;
            {
                std::unique_lock lock(mutex);
                changed.wait(lock,[&]{return stop || requested;});
                if (stop) return;
                id=requested;
                requested=0;
            }
            auto cancelled=[&]{return stop || generation.load()!=id;};
            std::unique_ptr<Catalog> next;
            try { next=Launcher::scan(cancelled); }
            catch (const std::exception&) { /* an unavailable catalog is empty */ }
            {
                std::lock_guard lock(mutex);
                if (cancelled()) continue;
                result=std::move(next);
                completed=id;
                const uint64_t one=1;
                while (write(fd,&one,sizeof one)<0 && errno==EINTR) {}
            }
        }
    }
};
Launcher::Launcher() = default;
Launcher::~Launcher() = default;
void Launcher::snapshot() {
    cancel_snapshot();
    catalog=scan([]{return false;});
    reset();
}
int Launcher::completion_fd() {
    if (!worker) {
        try {
            auto next=std::make_unique<Worker>();
            if (next->fd<0) return -1;
            next->thread=std::thread([raw=next.get()]{raw->run();});
            worker=std::move(next);
        } catch (const std::exception&) { return -1; }
    }
    return worker->fd;
}
bool Launcher::begin_snapshot() {
    cancel_snapshot();
    if (completion_fd()<0) return false;
    pending=true;
    {
        std::lock_guard lock(worker->mutex);
        worker->requested=++worker->generation;
    }
    worker->changed.notify_one();
    return true;
}
bool Launcher::consume_snapshot() {
    if (!worker) return false;
    uint64_t count;
    while (read(worker->fd,&count,sizeof count)<0 && errno==EINTR) {}
    {
        std::lock_guard lock(worker->mutex);
        if (!pending || worker->completed!=worker->generation) return false;
        catalog=std::move(worker->result);
        worker->completed=0;
    }
    pending=false;
    // Keep typed text and calculator/emoji selection during loading.
    if (mode()==SearchMode::apps) {
        auto navigation=std::move(queued_nav);
        filter();
        for (auto action:navigation) switch(action) {
        case Nav::previous: step(-1); break;
        case Nav::next: step(1); break;
        case Nav::page_up: page(-1); break;
        case Nav::page_down: page(1); break;
        case Nav::first: jump(false); break;
        case Nav::last: jump(true); break;
        }
    }
    return true;
}
void Launcher::cancel_snapshot() {
    std::unique_ptr<Catalog> discarded;
    if (worker) {
        std::lock_guard lock(worker->mutex);
        ++worker->generation;
        worker->requested=worker->completed=0;
        discarded=std::move(worker->result);
    }
    pending=false;
    queued_nav.clear();
    catalog.reset();
    std::vector<std::size_t>().swap(matches);
    tools={};
    query.clear();
    first_row=selected=0;
}
void Launcher::filter() {
    matches.clear(); queued_nav.clear(); first_row=selected=0;
    tools=search_tools(query);
    if (mode()!=SearchMode::apps || !catalog) return;
    const auto text=fold(query.c_str());
    std::array<std::vector<std::size_t>,3> ranks;
    for (std::size_t i=0;i<catalog->entries.size();++i) {
        const auto& e=catalog->entries[i];
        if (e.normalized.starts_with(text)) ranks[0].push_back(i);
        else if (e.normalized.find(text)!=e.normalized.npos) ranks[1].push_back(i);
        else if (e.extra.find(text)!=e.extra.npos) ranks[2].push_back(i);
    }
    for (auto& rank:ranks) matches.insert(matches.end(),rank.begin(),rank.end());
}
void Launcher::reset() { query.clear(); filter(); }
void Launcher::append(std::string_view text) {
    if (text.empty() || query.size()+text.size() > max_query || !g_utf8_validate(text.data(),text.size(),nullptr) ||
        g_unichar_iscntrl(g_utf8_get_char(text.data()))) return;
    query += text;
    filter();
}
void Launcher::backspace() {
    if (!query.empty()) {
        auto* prev = g_utf8_find_prev_char(query.data(),query.data()+query.size());
        query.resize(prev ? static_cast<std::size_t>(prev-query.data()) : 0);
        filter();
    }
}
bool Launcher::queue(Nav action) {
    if (!pending || mode()!=SearchMode::apps) return false;
    // Preserve navigation typed during indexing, but never queue a launch.
    if (queued_nav.size()<128) queued_nav.push_back(action);
    return true;
}
void Launcher::step(int direction) {
    if (queue(direction<0?Nav::previous:Nav::next)) return;
    if (auto n=count()) selected = (selected+n+direction) % n;
}
void Launcher::page(int direction) {
    if (queue(direction>0?Nav::page_down:Nav::page_up)) return;
    const auto n=count();
    if (!n) return;
    auto shift=[&](std::size_t i) {
        return direction>0 ? std::min(n-1,i+page_size) : i-std::min(i,page_size);
    };
    selected=shift(selected);
    first_row=shift(first_row);
}
void Launcher::jump(bool last) {
    if (queue(last?Nav::last:Nav::first)) return;
    selected=last && count() ? count()-1 : 0;
}
std::size_t Launcher::viewport(std::size_t rows) {
    page_size=std::max<std::size_t>(1,rows);
    // Keep an on-screen selection anchored when reversing direction. Fill
    // spare rows after an output resize without moving the selected result.
    const auto last_start=count()-std::min(count(),page_size);
    const auto min_start=selected+1-std::min(selected+1,page_size);
    return first_row=std::clamp(first_row,min_start,std::min(selected,last_start));
}
std::string_view Launcher::empty_hint() const {
    return mode()==SearchMode::apps ? std::string_view("No matching applications") : tools.notice;
}
std::string_view Launcher::copy_value() const {
    return selected<tools.rows.size() ? std::string_view(tools.rows[selected].value) : std::string_view{};
}
std::string_view Launcher::title(std::size_t row) const {
    return mode()==SearchMode::apps ? catalog->entries[matches[row]].title : tools.rows[row].label;
}
cairo_surface_t* Launcher::icon(std::size_t row) const {
    if (mode()!=SearchMode::apps) return nullptr;
    auto id=matches[row];
    auto& cache=catalog->icons;
    if (auto it=cache.find(id); it!=cache.end()) return it->second.get();
    if (cache.size()>=128) cache.clear();
    std::unique_ptr<char,decltype(&g_free)> name(g_desktop_app_info_get_string(catalog->entries[id].app.get(),"Icon"),g_free);
    return cache.emplace(id,name ? load_app_icon(name.get(),catalog->roots) : AppIcon{}).first->second.get();
}
bool Launcher::launch(const std::string& display, bool native, std::string& error, bool qt_disable_window_decoration) const {
    if (mode()!=SearchMode::apps || matches.empty()) return false;
    const auto& entry = catalog->entries[matches[selected]];
    auto now=files::inspect(entry.root,"applications",entry.source,desktop_limit);
    if (!now || !files::unchanged(entry.stamp,*now)) {
        error = "Application entry changed. Reopen the launcher to refresh the list.";
        return false;
    }
    std::unique_ptr<GAppLaunchContext, decltype(&g_object_unref)> context{g_app_launch_context_new(),g_object_unref};
    rift::child_environment(display, native, qt_disable_window_decoration, [&](const char* key, const char* value) {
        if (value) g_app_launch_context_setenv(context.get(), key, value);
        else g_app_launch_context_unsetenv(context.get(), key);
    });
    GError* raw{};
    // Only the saved Desktop Entry supplies argv. The query never leaves Rift
    // and no shell is used to expand it. No desktop or process env is modified.
    const bool success = g_desktop_app_info_launch_uris_as_manager(G_DESKTOP_APP_INFO(entry.app.get()),
        nullptr,context.get(),G_SPAWN_SEARCH_PATH,[](gpointer){
            sigset_t empty; sigemptyset(&empty); sigprocmask(SIG_SETMASK,&empty,nullptr);
        },nullptr,nullptr,nullptr,&raw);
    std::unique_ptr<GError,decltype(&g_error_free)> failure{raw,g_error_free};
    if (!success) error = raw ? raw->message : "Cannot start application";
    return success;
}
}
