#include "launcher.hpp"
#include <gio/gdesktopappinfo.h>
#include <algorithm>
#include <csignal>
#include <filesystem>
#include <sys/stat.h>
#include <unistd.h>

namespace rift::eidos {
namespace {
constexpr std::size_t max_results = 5, max_query = 256;
std::string fold(const char* text) {
    std::unique_ptr<gchar,decltype(&g_free)> valid{g_utf8_make_valid(text,-1),g_free};
    std::unique_ptr<gchar,decltype(&g_free)> folded{g_utf8_casefold(valid.get(),-1),g_free};
    std::unique_ptr<gchar,decltype(&g_free)> normalized{g_utf8_normalize(folded.get(),-1,G_NORMALIZE_DEFAULT_COMPOSE),g_free};
    return normalized.get();
}
bool fingerprint(const std::string& filename, struct stat& st) {
    // Limit discovery to the installed XDG catalogs. Ignore links and entries
    // writable by another user. User catalog entries are trusted like config.
    namespace fs = std::filesystem;
    const auto path = fs::path(filename);
    if (!path.is_absolute() || path.extension() != ".desktop" || path != path.lexically_normal()) return false;
    auto check = [&](const char* base, uid_t owner) {
        const auto root = fs::path(base) / "applications";
        const auto rel = path.lexically_relative(root);
        if (rel.empty() || *rel.begin() == ".." || rel == ".") return false;
        fs::path current = path;
        while (true) {
            struct stat item{};
            if (lstat(current.c_str(),&item) != 0 || item.st_uid != owner || (item.st_mode & (S_IWGRP|S_IWOTH))) return false;
            if (current == path) {
                if (!S_ISREG(item.st_mode) || item.st_size <= 0 || item.st_size > 128*1024) return false;
                st = item;
            } else if (!S_ISDIR(item.st_mode)) return false;
            if (current == root) return true;
            current = current.parent_path();
        }
    };
    if (check(g_get_user_data_dir(),geteuid())) return true;
    for (auto dirs = g_get_system_data_dirs(); *dirs; ++dirs)
        if (check(*dirs,0)) return true;
    return false;
}
bool unchanged(const struct stat& a, const struct stat& b) {
    return a.st_dev == b.st_dev && a.st_ino == b.st_ino && a.st_size == b.st_size &&
           a.st_ctim.tv_sec == b.st_ctim.tv_sec && a.st_ctim.tv_nsec == b.st_ctim.tv_nsec;
}
}
struct Launcher::Catalog {
    struct Entry {
        std::shared_ptr<GAppInfo> app;
        std::string filename, title, normalized, extra;
        struct stat stamp{};
    };
    std::vector<Entry> entries;
};
Launcher::Launcher() : catalog(std::make_unique<Catalog>()) {}
Launcher::~Launcher() = default;
void Launcher::snapshot() {
    // At session start only. Entries added after opening Rift are not executed.
    GList* all = g_app_info_get_all();
    for (auto* i = all; i && catalog->entries.size() < 4096; i = i->next) {
        auto* app = G_APP_INFO(i->data);
        if (!G_IS_DESKTOP_APP_INFO(app) || !g_app_info_should_show(app)) continue;
        auto* info = G_DESKTOP_APP_INFO(app);
        // Neither the host's D-Bus activation service nor terminal chooser
        // belongs to the nested display, so do not delegate launch to them.
        if (g_desktop_app_info_get_boolean(info,"DBusActivatable") ||
            g_desktop_app_info_get_boolean(info,"Terminal")) continue;
        auto* file = g_desktop_app_info_get_filename(info);
        auto* title = g_app_info_get_display_name(app);
        auto* exec = g_app_info_get_executable(app);
        struct stat stamp{};
        if (!file || !title || !*title || !exec || !*exec || !fingerprint(file,stamp)) continue;
        std::string extra = fold(g_app_info_get_id(app) ? g_app_info_get_id(app) : "");
        if (auto* keywords = g_desktop_app_info_get_keywords(info))
            for (; *keywords; ++keywords) { extra += ' '; extra += fold(*keywords); }
        std::unique_ptr<gchar,decltype(&g_free)> label{g_utf8_make_valid(title,-1),g_free};
        g_object_ref(app);
        catalog->entries.push_back({{app,g_object_unref},file,label.get(),fold(title),std::move(extra),stamp});
    }
    g_list_free_full(all,g_object_unref);
    std::ranges::sort(catalog->entries,{},&Catalog::Entry::normalized);
}
void Launcher::filter() {
    matches.clear(); selected = 0;
    const auto text = fold(query.c_str());
    for (int level=0; level<3 && matches.size()<max_results; ++level) {
        for (std::size_t i=0; i<catalog->entries.size() && matches.size()<max_results; ++i) {
            const auto& e = catalog->entries[i];
            const int rank = e.normalized.starts_with(text) ? 0 : e.normalized.find(text)!=e.normalized.npos ? 1 :
                             e.extra.find(text)!=e.extra.npos ? 2 : 3;
            if (rank == level) matches.push_back(i);
        }
    }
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
void Launcher::step(int direction) {
    if (!matches.empty()) selected = (selected + matches.size() + direction) % matches.size();
}
std::vector<std::string_view> Launcher::names() const {
    std::vector<std::string_view> names;
    for (auto i : matches) names.push_back(catalog->entries[i].title);
    return names;
}
bool Launcher::launch(const std::string& display, std::string& error) const {
    if (matches.empty()) return false;
    const auto& entry = catalog->entries[matches[selected]];
    struct stat now{};
    if (!fingerprint(entry.filename,now) || !unchanged(entry.stamp,now)) {
        error = "Application entry changed. Restart Rift to refresh the list.";
        return false;
    }
    std::unique_ptr<GAppLaunchContext, decltype(&g_object_unref)> context{g_app_launch_context_new(),g_object_unref};
    for (const char* key : {"DISPLAY", "WAYLAND_SOCKET", "XDG_ACTIVATION_TOKEN", "DESKTOP_STARTUP_ID"})
        g_app_launch_context_unsetenv(context.get(),key);
    g_app_launch_context_setenv(context.get(),"WAYLAND_DISPLAY",display.c_str());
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
