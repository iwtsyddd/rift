#include "catalog_files.hpp"
#include <glib.h>
#include <algorithm>
#include <unistd.h>

namespace rift::eidos::files {
namespace {
bool below(const fs::path& path, const fs::path& root) {
    auto rel=path.lexically_relative(root);
    return !rel.empty() && rel!="." && *rel.begin()!="..";
}
// A sticky shared ancestor such as /tmp is safe only above the catalog
// (all children on the way to the file must still have trusted owners).
bool directories(fs::path p, const fs::path& root, uid_t owner) {
    for (; !p.empty(); p=p.parent_path()) {
        struct stat st{};
        if (lstat(p.c_str(),&st) || !S_ISDIR(st.st_mode) ||
            (st.st_uid!=owner && st.st_uid!=0)) return false;
        if ((st.st_mode & 0022) && !(st.st_uid==0 && (st.st_mode&S_ISVTX) && below(root,p))) return false;
        if (p==p.root_path()) return true;
    }
    return false;
}
}
std::vector<Root> data_roots() {
    std::vector<Root> roots;
    fs::path user=g_get_user_data_dir(), home=g_get_home_dir();
    const auto location=[](const char* key,const fs::path& fallback) {
        const auto* value=g_getenv(key);
        return value && fs::path(value).is_absolute() ? fs::path(value).lexically_normal() : fallback;
    };
    const auto user_fp=location("FLATPAK_USER_DIR",user/"flatpak");
    const auto system_fp=location("FLATPAK_SYSTEM_DIR","/var/lib/flatpak");
    const auto add=[&](fs::path p) {
        if (!p.is_absolute()) return;
        p=p.lexically_normal();
        if (p.filename().empty()) p=p.parent_path();
        if (std::ranges::any_of(roots,[&](auto& r){ return r.data==p; })) return;
        fs::path install;
        if (p==user_fp/"exports/share") install=user_fp;
        if (p==system_fp/"exports/share") install=system_fp;
        roots.push_back({p,install,(p==user || p==user_fp/"exports/share" || below(p,user) || below(p,home)) ? geteuid() : 0});
    };
    add(user);
    for (auto dirs=g_get_system_data_dirs(); *dirs; ++dirs) add(*dirs);
    add(user_fp/"exports/share"); add(system_fp/"exports/share");
    return roots;
}
std::optional<File> inspect(const Root& root, const fs::path& subtree, const fs::path& path, std::size_t limit) {
    const auto prefix=root.data/subtree;
    if (!path.is_absolute() || path!=path.lexically_normal() || !below(path,prefix) ||
        !directories(path.parent_path(),prefix,root.owner)) return {};
    struct stat link{};
    if (lstat(path.c_str(),&link) || (link.st_uid!=0 && link.st_uid!=root.owner &&
        !(S_ISREG(link.st_mode) && link.st_uid==geteuid()))) return {};
    fs::path real=path;
    if (S_ISLNK(link.st_mode)) {
        std::error_code ec;
        real=fs::canonical(path,ec);
        if (ec || real.extension()!=path.extension()) return {};
        bool deployed=false;
        if (!root.installation.empty() && below(real,root.installation/"app")) {
            // app/<id>/<arch>/<branch>/<deployment>/{export,files}/share/...
            auto rel=real.lexically_relative(root.installation/"app");
            auto it=rel.begin();
            fs::path base=root.installation/"app";
            for (int i=0;i<4 && it!=rel.end();++i,++it) base/=*it;
            deployed=below(real,base/"export/share"/subtree) ||
                (subtree!="applications" && below(real,base/"files/share"/subtree));
        }
        if ((!below(real,prefix) && !deployed) || !directories(real.parent_path(),prefix,root.owner)) return {};
    }
    struct stat st{};
    if (lstat(real.c_str(),&st) || !S_ISREG(st.st_mode) || (st.st_uid!=root.owner && st.st_uid!=0 && st.st_uid!=geteuid()) ||
        (st.st_mode&0022) || st.st_size<=0 || static_cast<std::uintmax_t>(st.st_size)>limit) return {};
    return File{real,st};
}
bool unchanged(const File& x, const File& y) {
    const auto& a=x.stamp; const auto& b=y.stamp;
    return x.path==y.path && a.st_dev==b.st_dev && a.st_ino==b.st_ino && a.st_size==b.st_size &&
        a.st_ctim.tv_sec==b.st_ctim.tv_sec && a.st_ctim.tv_nsec==b.st_ctim.tv_nsec;
}
}
