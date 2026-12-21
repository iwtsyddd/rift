#include "config_file.hpp"
#include <array>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace rift {
namespace { constexpr std::size_t byte_limit = 16 * 1024; }
std::optional<std::string> read_config(const std::string& path, std::string& error, bool* missing) {
    if (missing) *missing = false;
    if (path.empty() || path.front()!='/') { error="config path must be absolute"; return {}; }
    // O_NONBLOCK prevents waiting on a FIFO before we can reject non-regular files.
    int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
    if (fd < 0) {
        if (missing) *missing = errno == ENOENT;
        error = std::strerror(errno); return {};
    }
    struct stat st{};
    if (fstat(fd,&st) != 0 || !S_ISREG(st.st_mode) || st.st_uid != geteuid() ||
        (st.st_mode & (S_IWGRP|S_IWOTH)) || st.st_size > static_cast<off_t>(byte_limit)) {
        close(fd); error="expected a small regular file owned by you and not writable by others"; return {};
    }
    std::array<char,byte_limit+1> buf;
    size_t n = 0;
    while (n < buf.size()) {
        auto got = read(fd,buf.data()+n,buf.size()-n);
        if (got < 0 && errno == EINTR) continue;
        if (got < 0) { error = std::strerror(errno); close(fd); return {}; }
        if (!got) break;
        n += static_cast<size_t>(got);
    }
    close(fd);
    if (n > byte_limit) { error = "oversized config"; return {}; }
    error.clear();
    return std::string(buf.data(),n);
}
std::string config_path(std::string_view filename) {
    if (auto* p = std::getenv("XDG_CONFIG_HOME"); p && *p=='/') return std::string(p)+"/rift/"+std::string(filename);
    if (auto* p = std::getenv("HOME"); p && *p=='/') return std::string(p)+"/.config/rift/"+std::string(filename);
    return {};
}
}
