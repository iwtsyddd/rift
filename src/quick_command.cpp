#include "quick.hpp"
#include <algorithm>
#include <array>
#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <poll.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
extern char **environ;
namespace rift::eidos {
// Commands are optional OS tools, never supplied by Lua. Input closed, bounded stdout,
// no inherited compositor sockets, a fixed locale, and a short wall-clock timeout.
Reply quick_command(const Args &a) {
    constexpr std::array tools{"pactl",         "playerctl", "nmcli", "iw",    "bluetoothctl",
                               "brightnessctl", "makoctl",   "gdbus", "busctl"};
    if (a.empty() || a.size() > 35 || std::ranges::find(tools, a.front()) == tools.end())
        return {};
    std::string exe = "/usr/bin/" + a.front();
    if (access(exe.c_str(), X_OK))
        return {};
    std::vector<char *> argv;
    for (const auto &v : a) {
        if (v.size() > 512 || v.find('\0') != v.npos)
            return {};
        argv.push_back(const_cast<char *>(v.c_str()));
    }
    argv.push_back(nullptr);
    std::vector<char *> env;
    for (auto e = environ; *e; ++e)
        if (!std::string_view(*e).starts_with("LC_ALL="))
            env.push_back(*e);
    char locale[] = "LC_ALL=C.UTF-8";
    env.push_back(locale);
    env.push_back(nullptr);
    int f[2];
    if (pipe2(f, O_CLOEXEC))
        return {};
    struct Fd {
        int fd;
        ~Fd() {
            if (fd >= 0)
                close(fd);
        }
    } rd{f[0]}, wr{f[1]};
    if (rd.fd < 3 || wr.fd < 3 || fcntl(rd.fd, F_SETFL, O_NONBLOCK) < 0)
        return {};
    posix_spawn_file_actions_t fa;
    if (posix_spawn_file_actions_init(&fa))
        return {};
    pid_t pid{};
    const int err = posix_spawn_file_actions_addopen(&fa, 0, "/dev/null", O_RDONLY, 0) ||
                    posix_spawn_file_actions_adddup2(&fa, wr.fd, 1) ||
                    posix_spawn_file_actions_addopen(&fa, 2, "/dev/null", O_WRONLY, 0) ||
                    posix_spawn_file_actions_addclosefrom_np(&fa, 3) ||
                    posix_spawn(&pid, exe.c_str(), &fa, nullptr, argv.data(), env.data());
    posix_spawn_file_actions_destroy(&fa);
    if (err)
        return {};
    close(wr.fd);
    wr.fd = -1;
    auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(400);
    std::string result;
    bool eof = false;
    while (std::chrono::steady_clock::now() < end) {
        if (eof) {
            int status{};
            auto got = waitpid(pid, &status, WNOHANG);
            if (got == pid)
                return WIFEXITED(status) && WEXITSTATUS(status) == 0 ? Reply(result) : std::nullopt;
            if (got < 0 && errno != EINTR)
                return {};
            poll(nullptr, 0, 2);
            continue;
        }
        pollfd p{rd.fd, POLLIN, 0};
        int ready = poll(&p, 1, 20);
        if (ready < 0 && errno != EINTR)
            break;
        if (ready <= 0)
            continue;
        char buf[1024];
        auto n = read(rd.fd, buf, sizeof buf);
        if (n < 0 && (errno == EINTR || errno == EAGAIN))
            continue;
        if (n < 0 || result.size() + size_t(n) > 16384)
            break;
        if (!n)
            eof = true;
        else
            result.append(buf, n);
    }
    kill(pid, SIGKILL);
    while (waitpid(pid, nullptr, 0) < 0 && errno == EINTR) {
    }
    return {};
}
} // namespace rift::eidos
